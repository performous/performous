#include "webmike.hh"

#include "analyzer.hh"
#include "audio.hh"
#include "color.hh"
#include "configuration.hh"
#include "fs.hh"
#include "log.hh"
#include "microphones.hh"
#include "requesthandler.hh"  // httplib.h, as the webserver includes it, and nlohmann::json
#include "webserver.hh"

#ifndef CPPHTTPLIB_SSL_ENABLED
#error "Web microphones need cpp-httplib with OpenSSL support (CPPHTTPLIB_OPENSSL_SUPPORT)"
#endif

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace webmike {

namespace {
	constexpr std::size_t kMaxSlots = 16;
	/// The server's port, if it is free; else any
	constexpr int kPort = 47301;
	/// A pitch that came longer ago than this counts as silence: the phone has stopped sending
	constexpr std::int64_t kStaleUs = 250'000;
	/// A phone that sends nothing (not even a pong) for this long is gone
	constexpr std::int64_t kSilentUs = 4'000'000;
	/// The phones are pinged this often: they give up on a connection without pings for 3 s
	constexpr std::int64_t kPingUs = 500'000;
	constexpr std::int64_t kStatsUs = 5'000'000;
	/// Analyzer needs a sample rate, though a remote one never analyses any audio
	constexpr double kUnusedRate = 48000.0;
	/// A microphone with no phone is grey
	constexpr std::uint32_t kNoPhoneColour = 0x808080;
	/// The certificate is made again when it has fewer days than this left
	constexpr long kCertDays = 397;  // The most that browsers allow a certificate
	constexpr long kRenewDays = 30;

	std::int64_t nowUs() {
		using namespace std::chrono;
		return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
	}

	std::string hostName() {
		char host[256] = {};
#ifndef _WIN32
		if (gethostname(host, sizeof host - 1) != 0) host[0] = '\0';
#endif
		return host;
	}

	/// The folder that keeps the certificate and the code, so that phones that have them need nothing new
	fs::path keptDir() { return PathCache::getConfigDir() / "webmike"; }

	std::string readText(fs::path const& file) {
		fs::ifstream in(file, std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		return text.str();
	}

	/// The code that phones need, in the address that Performous shows: eight letters and digits, from Crockford's
	/// base 32 (no I, L, O or U). Kept in the config folder, so that the address stays the same when Performous starts
	/// again; deleting it there gives a new one.
	std::string pairingCode() {
		static constexpr char letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
		fs::path const file = keptDir() / "code.txt";
		std::string code = readText(file);
		if (code.size() == 8 && code.find_first_not_of(letters) == std::string::npos) return code;
		std::random_device random;
		code.clear();
		for (int i = 0; i < 8; ++i) code += letters[random() % 32];
		try {
			fs::create_directories(keptDir());
			fs::ofstream(file, std::ios::binary | std::ios::trunc) << code;
		} catch (std::exception const& e) {
			SpdLogger::warn(LogSystem::WEBSERVER, "Web microphones: could not save the code in {}: {}", file, e.what());
		}
		return code;
	}

	/// Compares in a time that does not depend on where they differ
	bool sameCode(std::string const& a, std::string const& b) {
		if (a.size() != b.size()) return false;
		unsigned char diff = 0;
		for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
		return diff == 0;
	}

	/// A phone's name, for the log: control characters removed, at most 40 bytes, ending in a whole UTF-8 character
	std::string cleanName(std::string const& name) {
		std::string out;
		for (char c: name) if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f && out.size() < 40) out += c;
		if (out.size() == 40) {
			while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
			if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
		}
		return out.empty() ? "Web Mike" : out;
	}

	std::string formatColour(std::uint32_t rgb) { return fmt::format("#{:06x}", rgb & 0xFFFFFF); }

	/// 0xRRGGBB (sRGB), as a microphone colour is shown (Color holds linear RGB).
	std::uint32_t toRgb(Color const& colour) {
		auto byte = [](float linear) {
			float const v = linear <= 0.0031308f ? 12.92f * linear : 1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f;
			return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
		};
		return byte(colour.r) << 16 | byte(colour.g) << 8 | byte(colour.b);
	}

	/// How different two colours look: the "redmean" approximation, squared
	double distance(std::uint32_t a, std::uint32_t b) {
		auto channel = [](std::uint32_t c, int shift) { return static_cast<double>((c >> shift) & 0xFF); };
		double const r = 0.5 * (channel(a, 16) + channel(b, 16));
		double const dr = channel(a, 16) - channel(b, 16), dg = channel(a, 8) - channel(b, 8), db = channel(a, 0) - channel(b, 0);
		return (2.0 + r / 256.0) * dr * dr + 4.0 * dg * dg + (2.0 + (255.0 - r) / 256.0) * db * db;
	}

	/// A colour for each of n slots, each as far as can be from the others, from grey and from the reserved ones
	/// (the wired microphones')
	std::vector<std::uint32_t> pickColours(std::size_t n, std::vector<std::uint32_t> reserved) {
		std::vector<std::uint32_t> candidates;
		for (int hue = 0; hue < 360; hue += 15) {
			for (auto [s, v]: {std::pair{1.0, 1.0}, {0.55, 1.0}, {1.0, 0.6}}) {
				double const h = hue / 60.0, c = v * s, x = c * (1.0 - std::abs(std::fmod(h, 2.0) - 1.0)), m = v - c;
				std::array<double, 3> rgb = h < 1 ? std::array{c, x, 0.0} : h < 2 ? std::array{x, c, 0.0} : h < 3 ? std::array{0.0, c, x}
				  : h < 4 ? std::array{0.0, x, c} : h < 5 ? std::array{x, 0.0, c} : std::array{c, 0.0, x};
				std::uint32_t colour = 0;
				for (double ch: rgb) colour = colour << 8 | static_cast<std::uint32_t>(std::lround((ch + m) * 255.0));
				candidates.push_back(colour);
			}
		}
		reserved.push_back(kNoPhoneColour);
		std::vector<std::uint32_t> picked;
		while (picked.size() < n) {
			std::uint32_t best = candidates.front();
			double bestDistance = -1.0;
			for (auto candidate: candidates) {
				double nearest = 1e12;
				for (auto other: reserved) nearest = std::min(nearest, distance(candidate, other));
				if (nearest > bestDistance) { bestDistance = nearest; best = candidate; }
			}
			picked.push_back(best);
			reserved.push_back(best);
		}
		return picked;
	}

	// ---------- The certificate ----------

	struct Pem {
		std::string cert, key;
	};

	/// Whether it is a certificate that is still good for kRenewDays
	bool lasting(std::string const& certPem) {
		std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(certPem.data(), static_cast<int>(certPem.size())), BIO_free);
		std::unique_ptr<X509, decltype(&X509_free)> cert(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr), X509_free);
		std::time_t renew = std::time(nullptr) + kRenewDays * 24 * 3600;
		return cert && X509_cmp_time(X509_get0_notAfter(cert.get()), &renew) > 0;
	}

	/// A new self-signed certificate for these names (subjectAltName: "IP:192.168.1.2,DNS:name.local")
	Pem makeCertificate(std::string const& names) {
		auto check = [](bool ok, char const* what) { if (!ok) throw std::runtime_error(std::string("making the certificate: ") + what); };
		std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(EVP_EC_gen("P-256"), EVP_PKEY_free);
		check(!!key, "key");
		std::unique_ptr<X509, decltype(&X509_free)> cert(X509_new(), X509_free);
		check(!!cert && X509_set_version(cert.get(), X509_VERSION_3), "version");
		std::array<unsigned char, 16> serial{};
		check(RAND_bytes(serial.data(), static_cast<int>(serial.size())) == 1, "serial");
		serial[0] &= 0x7F;  // Positive
		std::unique_ptr<BIGNUM, decltype(&BN_free)> number(BN_bin2bn(serial.data(), static_cast<int>(serial.size()), nullptr), BN_free);
		check(number && BN_to_ASN1_INTEGER(number.get(), X509_get_serialNumber(cert.get())), "serial");
		check(X509_gmtime_adj(X509_getm_notBefore(cert.get()), -24 * 3600) && X509_gmtime_adj(X509_getm_notAfter(cert.get()), kCertDays * 24 * 3600), "dates");
		check(X509_set_pubkey(cert.get(), key.get()), "public key");
		X509_NAME* name = X509_get_subject_name(cert.get());
		check(X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<unsigned char const*>("Performous microphones"), -1, -1, 0)
		  && X509_set_issuer_name(cert.get(), name), "name");
		// What openssl req -x509 makes, which browsers have been seen to accept once the user agrees
		X509V3_CTX ctx;
		X509V3_set_ctx_nodb(&ctx);
		X509V3_set_ctx(&ctx, cert.get(), cert.get(), nullptr, nullptr, 0);
		for (auto const& [nid, value]: {std::pair<int, std::string>{NID_subject_key_identifier, "hash"}, {NID_authority_key_identifier, "keyid:always"},
		  {NID_basic_constraints, "critical,CA:TRUE"}, {NID_subject_alt_name, names}}) {
			X509_EXTENSION* ext = X509V3_EXT_conf_nid(nullptr, &ctx, nid, value.c_str());
			bool const added = ext && X509_add_ext(cert.get(), ext, -1);
			X509_EXTENSION_free(ext);
			check(added, "extension");
		}
		check(X509_sign(cert.get(), key.get(), EVP_sha256()) > 0, "signature");
		auto pem = [&](auto write) {
			std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new(BIO_s_mem()), BIO_free);
			check(bio && write(bio.get()), "PEM");
			char* data = nullptr;
			long const size = BIO_get_mem_data(bio.get(), &data);
			return std::string(data, static_cast<std::size_t>(size));
		};
		return {pem([&](BIO* b) { return PEM_write_bio_X509(b, cert.get()); }),
		  pem([&](BIO* b) { return PEM_write_bio_PrivateKey(b, key.get(), nullptr, nullptr, 0, nullptr, nullptr); })};
	}

	/// The certificate from the config folder, if it is for these names and lasts; else a new one, saved there. The
	/// same one each time means that a phone, once it has accepted it, does not ask again.
	Pem certificate(std::string const& names) {
		fs::path const dir = keptDir();
		Pem pem{readText(dir / "cert.pem"), readText(dir / "key.pem")};
		if (readText(dir / "names.txt") == names && !pem.key.empty() && lasting(pem.cert)) return pem;
		SpdLogger::info(LogSystem::WEBSERVER, "Web microphones: making a certificate for {}", names);
		pem = makeCertificate(names);
		try {
			fs::create_directories(dir);
			fs::ofstream(dir / "key.pem", std::ios::binary | std::ios::trunc).close();
			fs::permissions(dir / "key.pem", fs::perms::owner_read | fs::perms::owner_write);  // Before the key goes in
			fs::ofstream(dir / "key.pem", std::ios::binary | std::ios::trunc) << pem.key;
			fs::ofstream(dir / "cert.pem", std::ios::binary | std::ios::trunc) << pem.cert;
			fs::ofstream(dir / "names.txt", std::ios::binary | std::ios::trunc) << names;
		} catch (std::exception const& e) {
			SpdLogger::warn(LogSystem::WEBSERVER, "Web microphones: could not save the certificate in {}: {}", dir, e.what());
		}
		return pem;
	}

	// ---------- The server ----------

	/// The page and the phones' connections, on HTTPS. Each phone holds one of the slots while connected.
	class Server {
	  public:
		Server(Pem const& pem, std::string code): m_code(std::move(code)) {
			m_http = makeHttp(pem);
			if (m_http->bind_to_port("0.0.0.0", kPort)) m_port = kPort;
			else {
				m_http = makeHttp(pem);  // A server that failed to bind cannot try again
				m_port = m_http->bind_to_any_port("0.0.0.0");
			}
			if (m_port <= 0) throw std::runtime_error("no port to listen on");
			m_thread = std::thread([this] { m_http->listen_after_bind(); });
		}
		~Server() {
			m_stopping = true;
			m_http->stop();
			if (m_thread.joinable()) m_thread.join();
		}
		int port() const { return m_port; }

		/// How many slots, and the colour of each, for the phones. A phone in a slot that goes is disconnected.
		void setSlots(std::vector<std::string> colours) {
			std::lock_guard<std::mutex> l(m_mutex);
			m_colours = std::move(colours);
		}
		/// Whether each slot has a phone
		std::vector<bool> connected() {
			std::lock_guard<std::mutex> l(m_mutex);
			std::vector<bool> result;
			for (std::size_t slot = 0; slot < m_colours.size(); ++slot) result.push_back(m_slots[slot].owner != 0);
			return result;
		}
		/// The pitch that a slot's phone sent last, if it is recent
		std::optional<Analyzer::RemoteTone> tone(std::size_t slot) {
			std::lock_guard<std::mutex> l(m_mutex);
			if (slot >= m_colours.size()) return std::nullopt;
			Slot const& s = m_slots[slot];
			if (s.owner == 0 || s.freq <= 0.0 || nowUs() - s.heardUs > kStaleUs) return std::nullopt;
			return Analyzer::RemoteTone{s.freq, s.db};
		}

	  private:
		std::unique_ptr<httplib::SSLServer> makeHttp(Pem const& pem) {
			auto http = std::make_unique<httplib::SSLServer>(httplib::SSLServer::PemMemory{pem.cert.data(), pem.cert.size(),
			  pem.key.data(), pem.key.size(), nullptr, 0, nullptr});
			if (!http->is_valid()) throw std::runtime_error("the HTTPS server did not accept its certificate");
			// A thread for each phone's connection, and some for the page
			http->new_task_queue = [] { return new httplib::ThreadPool(4, kMaxSlots + 8); };
			// Each WebSocket frame goes out in two writes (header, payload): without this, the second waits for the
			// phone's delayed acknowledgement of the first, up to 40 ms
			http->set_tcp_nodelay(true);
			http->Get("/", [](httplib::Request const&, httplib::Response& res) { serve(res, "mic.html", "text/html; charset=utf-8"); });
			http->Get("/mic-worklet.js", [](httplib::Request const&, httplib::Response& res) { serve(res, "mic-worklet.js", "text/javascript"); });
			// Problems that the page finds before it has a connection
			http->Post("/report", [](httplib::Request const& req, httplib::Response& res) {
				SpdLogger::info(LogSystem::WEBSERVER, "Web microphone page at {}: {}", req.remote_addr, req.body.substr(0, 2000));
				res.status = 204;
			});
			http->WebSocket("/mic", [this](httplib::Request const&, httplib::ws::WebSocket& ws) { handle(ws); });
			return http;
		}

		struct Slot {
			std::uint64_t owner = 0;  ///< The connection that holds it; 0 for none
			std::string phone;        ///< The phone's own id, which it keeps
			double freq = 0.0, db = -200.0;
			std::int64_t heardUs = 0;  ///< When that pitch came
		};

		static void serve(httplib::Response& res, std::string const& name, char const* type) {
			try {
				res.set_content(readText(findWebFile(name)), type);
				res.set_header("Cache-Control", "no-cache");
			} catch (std::exception const& e) {
				res.status = 404;
				res.set_content(e.what(), "text/plain");
			}
		}

		/// A slot for a phone: the one it already holds (it has connected again, and the old connection has not yet
		/// timed out), else the one it last had if that is free, else the first free one.
		std::optional<std::size_t> take(std::string const& phone, std::uint64_t connection) {
			std::lock_guard<std::mutex> l(m_mutex);
			std::optional<std::size_t> found;
			for (std::size_t slot = 0; slot < m_colours.size() && !found && !phone.empty(); ++slot)
				if (m_slots[slot].owner != 0 && m_slots[slot].phone == phone) found = slot;
			if (auto it = m_lastSlot.find(phone); !found && it != m_lastSlot.end() && it->second < m_colours.size() && m_slots[it->second].owner == 0)
				found = it->second;
			for (std::size_t slot = 0; slot < m_colours.size() && !found; ++slot) if (m_slots[slot].owner == 0) found = slot;
			if (!found) return std::nullopt;
			m_slots[*found] = Slot{connection, phone};
			if (!phone.empty()) m_lastSlot[phone] = *found;
			return found;
		}
		bool owns(std::size_t slot, std::uint64_t connection) {
			std::lock_guard<std::mutex> l(m_mutex);
			return slot < m_colours.size() && m_slots[slot].owner == connection;
		}
		void release(std::size_t slot, std::uint64_t connection) {
			std::lock_guard<std::mutex> l(m_mutex);
			if (m_slots[slot].owner == connection) m_slots[slot] = Slot{};
		}
		void setPitch(std::size_t slot, std::uint64_t connection, double freq, double db) {
			std::lock_guard<std::mutex> l(m_mutex);
			Slot& s = m_slots[slot];
			if (s.owner != connection) return;
			s.freq = freq;
			s.db = db;
			s.heardUs = nowUs();
		}
		std::pair<std::size_t, std::string> slotInfo(std::size_t slot) {
			std::lock_guard<std::mutex> l(m_mutex);
			return {m_colours.size(), slot < m_colours.size() ? m_colours[slot] : std::string()};
		}

		/// One phone's connection, from its hello until it goes. It sends text (JSON) messages:
		///   {"t":"hello","code":C,"name":N,"phone":ID}, first; it is answered {"t":"welcome","slot":S,"slots":N,"colour":"#rrggbb"}
		///     or {"t":"error","msg":M,"final":B} (final: do not try again), and then closed
		///   {"t":"pong","id":I,"t1":T} to each {"t":"ping","id":I,"t1":T}, which come every 500 ms
		///   {"t":"state","muted":B}, {"t":"log","msg":M}
		/// and binary pitch packets: u8 1, u8 1, u16 n, u32 first frame's number, then n frames of i64 capture time (µs),
		/// f32 frequency (Hz, 0 for none), f32 level (dB); little-endian. Only the newest frame is used.
		void handle(httplib::ws::WebSocket& ws) {
			using httplib::ws::ReadResult;
			std::uint64_t const connection = ++m_connections;
			std::string const peer = ws.request().remote_addr;
			ws.set_read_timeout(0, 100'000);
			std::optional<std::size_t> slot;
			std::string name, message;
			std::int64_t heard = nowUs(), nextPing = heard, nextStats = heard + kStatsUs, rttUs = -1;
			std::uint32_t pings = 0, nextFrame = 0;
			std::size_t frames = 0, lost = 0;
			float lastFreq = 0.0f;
			auto refuse = [&](std::string const& why, bool final) {
				ws.send(nlohmann::json{{"t", "error"}, {"msg", why}, {"final", final}}.dump());
				ws.close();
			};
			while (!m_stopping && ws.is_open()) {
				auto const result = ws.read(message);
				auto const now = nowUs();
				if (result == ReadResult::Fail) break;
				if (result == ReadResult::Text || result == ReadResult::Binary) heard = now;
				if (result == ReadResult::Text) {
					auto const m = nlohmann::json::parse(message, nullptr, false);
					std::string const type = m.is_object() && m.contains("t") && m["t"].is_string() ? m["t"].get<std::string>() : "";
					auto text = [&](char const* key) { return m.contains(key) && m[key].is_string() ? m[key].get<std::string>() : std::string(); };
					if (type == "hello" && !slot) {
						if (!sameCode(text("code"), m_code)) {
							SpdLogger::notice(LogSystem::WEBSERVER, "Web microphone at {}: wrong code", peer);
							refuse("Wrong code: open the address that Performous shows, or scan its code", true);
							break;
						}
						name = cleanName(text("name"));
						slot = take(text("phone"), connection);
						auto const [slots, colour] = slotInfo(slot.value_or(0));
						if (!slot) {
							refuse(fmt::format("All {} microphones are in use", slots), false);
							break;
						}
						ws.send(nlohmann::json{{"t", "welcome"}, {"slot", *slot + 1}, {"slots", slots}, {"colour", colour}}.dump());
						SpdLogger::notice(LogSystem::AUDIO, "Network Player \"{}\" joined the game (web microphone {}, {}, at {})", name, *slot + 1, colour, peer);
					} else if (type == "pong" && m.contains("t1") && m["t1"].is_number()) {
						rttUs = now - m["t1"].get<std::int64_t>();
					} else if (type == "state" && slot) {
						bool const muted = m.contains("muted") && m["muted"].is_boolean() && m["muted"].get<bool>();
						SpdLogger::info(LogSystem::AUDIO, "Network Player \"{}\": microphone {}", name, muted ? "muted" : "on");
						if (muted) setPitch(*slot, connection, 0.0, -200.0);
					} else if (type == "log" && slot) {
						SpdLogger::debug(LogSystem::WEBSERVER, "Web microphone {} page: {}", *slot + 1, text("msg").substr(0, 500));
					}
				} else if (result == ReadResult::Binary && slot) {
					auto const* b = reinterpret_cast<unsigned char const*>(message.data());
					auto u32 = [b](std::size_t o) { return std::uint32_t{b[o]} | std::uint32_t{b[o + 1]} << 8 | std::uint32_t{b[o + 2]} << 16 | std::uint32_t{b[o + 3]} << 24; };
					std::size_t const n = message.size() >= 8 ? (std::size_t{b[2]} | std::size_t{b[3]} << 8) : 0;
					if (n > 0 && b[0] == 1 && b[1] == 1 && message.size() == 8 + 16 * n) {
						std::uint32_t const first = u32(4);
						if (frames > 0 && first - nextFrame < 0x80000000u) lost += first - nextFrame;  // Sequence numbers wrap
						nextFrame = first + static_cast<std::uint32_t>(n);
						frames += n;
						std::size_t const last = 8 + 16 * (n - 1);
						float const freq = std::bit_cast<float>(u32(last + 8)), db = std::bit_cast<float>(u32(last + 12));
						if (std::isfinite(freq) && std::isfinite(db)) {
							lastFreq = std::clamp(freq, 0.0f, 20000.0f);
							setPitch(*slot, connection, lastFreq, std::clamp(db, -200.0f, 0.0f));
						}
					}
				}
				if (now - heard > kSilentUs) {
					SpdLogger::info(LogSystem::WEBSERVER, "Web microphone at {}: nothing for {} s", peer, kSilentUs / 1'000'000);
					break;
				}
				if (!slot) continue;
				if (!owns(*slot, connection)) {
					// Its slot was removed (fewer microphones now), or the same phone connected again
					refuse("This microphone has gone from Performous", false);
					break;
				}
				if (now >= nextPing) {
					ws.send(nlohmann::json{{"t", "ping"}, {"id", ++pings}, {"t1", now}}.dump());
					nextPing = now + kPingUs;
				}
				if (now >= nextStats) {
					double const seconds = static_cast<double>(now - nextStats + kStatsUs) / 1e6;
					double const fps = static_cast<double>(frames) / seconds, rttMs = static_cast<double>(rttUs) / 1000.0;
					ws.send(nlohmann::json{{"t", "stats"}, {"fps", std::lround(fps)}, {"lost", lost}, {"rttMs", rttMs}}.dump());
					SpdLogger::debug(LogSystem::WEBSERVER, "Web microphone {}: {:.0f} frames/s, {} lost, round trip {:.1f} ms, last {:.1f} Hz", *slot + 1, fps, lost, rttMs, lastFreq);
					frames = lost = 0;
					nextStats = now + kStatsUs;
				}
			}
			if (slot) {
				release(*slot, connection);
				SpdLogger::notice(LogSystem::AUDIO, "Network Player \"{}\" left the game (web microphone {})", name, *slot + 1);
			}
			if (ws.is_open()) ws.close();
		}

		std::unique_ptr<httplib::SSLServer> m_http;
		std::string const m_code;
		int m_port = 0;
		std::thread m_thread;
		std::atomic<bool> m_stopping{false};
		std::atomic<std::uint64_t> m_connections{0};
		std::mutex m_mutex;  ///< Guards what follows
		std::array<Slot, kMaxSlots> m_slots;
		std::vector<std::string> m_colours;  ///< Of each slot that there is now
		std::map<std::string, std::size_t> m_lastSlot;  ///< The slot each phone had last, so that it keeps its colour
	};

	// ---------- The microphones ----------

	struct State {
		// The server, shared with the microphones' sources, which run on the singing engine's thread
		std::mutex serverMutex;
		std::shared_ptr<Server> server;
		// Main thread only
		std::size_t slots = 0;
		std::size_t failedSlots = 0;  ///< The server failed to start for this setting; not tried again until it changes
		std::string code;             ///< pairingCode()
		std::string address;          ///< This computer's on the network, when the server started
		std::vector<std::uint32_t> reserved;  ///< The wired microphones' colours, when the slots got theirs
		std::vector<std::uint32_t> colours;   ///< Each slot's
		std::vector<bool> connected;  ///< Which slots had a phone when the microphones last got their colours
		std::optional<std::size_t> announced;  ///< The number of network players last logged as accepted
	};
	State& state() {
		static State s;
		return s;
	}

	void stopServer(State& s) {
		std::shared_ptr<Server> old;
		{
			std::lock_guard<std::mutex> l(s.serverMutex);
			old.swap(s.server);
		}
		old.reset();  // Joins the server's threads
		s.slots = 0;
		s.connected.clear();
	}

	MenuNotice menuNotice(State const& s) {
		std::string const host = s.address.empty() ? "127.0.0.1" : s.address;
		return MenuNotice{fmt::format("https://{}:{}/#{}", host, s.server->port(), s.code), !s.address.empty()};
	}

	/// Logs how many network players are accepted, at the first call and whenever that changes
	void announce(State& s, std::size_t players) {
		if (s.announced == players) return;
		s.announced = players;
		if (players == 0) SpdLogger::notice(LogSystem::AUDIO, "Network Microphones: Disabled");
		else SpdLogger::notice(LogSystem::AUDIO, "Network Microphones: Accepting up to {} network players", players);
	}

	/// The microphone for a slot: reports the newest pitch its phone sent, if recent
	Analyzer::RemoteSource remoteSource(std::size_t slot) {
		return [slot]() -> std::optional<Analyzer::RemoteTone> {
			State& s = state();
			// Held while asking, so that the server is never destroyed on this thread
			std::lock_guard<std::mutex> l(s.serverMutex);
			return s.server ? s.server->tone(slot) : std::nullopt;
		};
	}

	/// The colours the other (wired) microphones show
	std::vector<std::uint32_t> hardwareColours(Audio& audio) {
		std::vector<std::uint32_t> colours;
		for (auto const& a: audio.analyzers()) if (!a.isRemote()) colours.push_back(toRgb(getMicrophoneColor(a.getId())));
		return colours;
	}

	/// Puts the remote microphones at the end of the analyzers, one per slot, named after their colour as "#rrggbb":
	/// the slot's while it has a phone, else grey (each a little different, so that no two have the same name). If
	/// there are as many as before, only their names change, which is safe on any screen; else they are all replaced,
	/// which is only safe in the main menu.
	void syncAnalyzers(Audio& audio, State const& s, std::vector<bool> const& connected) {
		auto& analyzers = audio.analyzers();
		std::vector<std::string> current, ids;
		for (auto const& a: analyzers) if (a.isRemote()) current.push_back(a.getId());
		for (std::size_t slot = 0; slot < connected.size(); ++slot)
			ids.push_back(formatColour(connected[slot] ? s.colours[slot] : kNoPhoneColour + 0x010101 * static_cast<std::uint32_t>(slot)));
		if (ids == current) return;
		// Ours are always the last: wired microphones are only made when the audio system starts
		if (ids.size() == current.size()) {
			std::size_t const first = analyzers.size() - ids.size();
			for (std::size_t slot = 0; slot < ids.size(); ++slot) analyzers[first + slot].setId(ids[slot]);
		} else {
			while (!analyzers.empty() && analyzers.back().isRemote()) analyzers.pop_back();
			for (std::size_t slot = 0; slot < ids.size(); ++slot) {
				analyzers.emplace_back(kUnusedRate, ids[slot]);
				analyzers.back().setRemoteSource(remoteSource(slot));
			}
		}
		std::string list;
		for (auto const& id: ids) list += (list.empty() ? "" : ", ") + id;
		SpdLogger::info(LogSystem::AUDIO, "Web microphones: {}{}{}", ids.size(), list.empty() ? "" : ": ", list);
	}
}

void updateMicrophones(Audio& audio) {
	State& s = state();
	std::size_t const wanted = std::min<std::size_t>(config["audio/net_mikes"].ui(), kMaxSlots);
	if (wanted != s.failedSlots) s.failedSlots = 0;
	if (wanted == 0 || wanted == s.failedSlots) {
		if (s.server) stopServer(s);
		syncAnalyzers(audio, s, {});
		announce(s, 0);
		return;
	}
	auto const reserved = hardwareColours(audio);
	std::size_t const room = AUDIO_MAX_ANALYZERS > reserved.size() ? AUDIO_MAX_ANALYZERS - reserved.size() : 0;
	std::size_t const count = std::min(wanted, room);
	if (count < wanted && count != s.slots)
		SpdLogger::warn(LogSystem::AUDIO, "Web microphones: room for only {} of {} beside the others", count, wanted);
	if (!s.server) {
		if (s.code.empty()) s.code = pairingCode();
		s.address = networkAddress();
		std::string names = "IP:127.0.0.1,DNS:localhost";
		if (!s.address.empty()) names = "IP:" + s.address + "," + names;
		if (auto const host = hostName(); !host.empty()) names += ",DNS:" + host + ".local";
		try {
			auto server = std::make_shared<Server>(certificate(names), s.code);
			std::lock_guard<std::mutex> l(s.serverMutex);
			s.server = std::move(server);
		} catch (std::exception const& e) {
			SpdLogger::error(LogSystem::WEBSERVER, "Web microphones: could not start, exception={}", e.what());
			s.failedSlots = wanted;
			syncAnalyzers(audio, s, {});
			announce(s, 0);
			return;
		}
		s.slots = 0;
		SpdLogger::notice(LogSystem::WEBSERVER, "Web microphones: phones open {}", menuNotice(s).address);
	}
	if (count != s.slots || reserved != s.reserved) {
		s.colours = pickColours(count, reserved);
		s.reserved = reserved;
		s.slots = count;
		std::vector<std::string> colours;
		for (auto colour: s.colours) colours.push_back(formatColour(colour));
		s.server->setSlots(std::move(colours));
	}
	s.connected = s.server->connected();
	syncAnalyzers(audio, s, s.connected);
	announce(s, count);
}

void updateColours(Audio& audio) {
	State& s = state();
	if (!s.server || audio.isSinging()) return;
	auto connected = s.server->connected();
	if (connected == s.connected) return;
	// After an audio restart ours are missing until the main menu: it adds them, in the right colours
	auto const& analyzers = audio.analyzers();
	auto const ours = std::count_if(analyzers.begin(), analyzers.end(), [](Analyzer const& a) { return a.isRemote(); });
	if (static_cast<std::size_t>(ours) != s.slots) return;
	syncAnalyzers(audio, s, connected);
	s.connected = std::move(connected);
}

void shutdown() {
	stopServer(state());
}

std::optional<MenuNotice> menuNotice() {
	State const& s = state();
	if (!s.server || s.slots == 0) return std::nullopt;
	return menuNotice(s);
}

}  // namespace webmike
