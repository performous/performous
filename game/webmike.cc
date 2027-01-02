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
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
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
	/// Reading from a phone waits this long at most. (Not written out in handle(): CodeQL takes the ' in a number for
	/// the start of a character, and then misses the function's comments)
	constexpr long kReadUs = 100'000;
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
	constexpr char kCertName[] = "Performous microphones";
	/// What a phone sends is small: longer messages and requests are refused
	constexpr std::size_t kMaxMessage = 16 * 1024;
	/// A phone's id (the page's have about 22 characters), and how many to remember
	constexpr std::size_t kMaxPhoneId = 64, kMaxPhones = 64;
	/// A phone says hello, with the code, as soon as it is connected: within this long, or it is disconnected
	constexpr std::int64_t kHelloUs = 4'000'000;
	/// A phone that no one has sung into for this long gives up its microphone, if another phone finds none free
	constexpr std::int64_t kIdleUs = 300'000'000;
	/// Connections that have not joined with the code: how many one address may have at once, and how long one may take
	/// when others are waiting
	constexpr std::size_t kMaxNewcomers = 12;
	constexpr std::int64_t kNewcomerUs = 15'000'000;
	/// The server's threads: one for each phone, and more than one address may take for the rest. Connections beyond
	/// those wait in a queue; beyond that they are closed, so that they cannot use up the game's file handles.
	constexpr std::size_t kMaxThreads = kMaxSlots + 32, kMaxQueued = 64;
	/// How many lines a minute those who have not joined may add to the log
	constexpr int kMaxStrangerLines = 30;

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

	/// The folder that keeps the certificate, so that phones that have accepted it are not asked again
	fs::path keptDir() { return PathCache::getConfigDir() / "webmike"; }

	std::string readText(fs::path const& file) {
		fs::ifstream in(file, std::ios::binary);
		std::ostringstream text;
		text << in.rdbuf();
		return text.str();
	}

	/// The code that phones need, in the address that Performous shows: eight letters and digits, from Crockford's
	/// base 32 (no I, L, O or U). A new one each time Performous starts, so that those who had an old one (from the
	/// last party, or from a log) need this one to join.
	std::string pairingCode() {
		static constexpr char letters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
		std::random_device random;
		std::string code;
		for (int i = 0; i < 8; ++i) code += letters[random() % 32];
		return code;
	}

	/// Compares in a time that does not depend on where they differ
	bool sameCode(std::string const& a, std::string const& b) {
		if (a.size() != b.size()) return false;
		unsigned char diff = 0;
		for (std::size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
		return diff == 0;
	}

	/// Text from the network, for the log: control characters become spaces, so that it stays on one line
	std::string printable(std::string text) {
		for (std::size_t i = 0; i < text.size(); ++i) {
			auto const c = static_cast<unsigned char>(text[i]);
			if (c < 0x20 || c == 0x7F) text[i] = ' ';
			else if (c == 0xC2 && i + 1 < text.size() && (static_cast<unsigned char>(text[i + 1]) & 0xE0) == 0x80) text[i] = text[i + 1] = ' ';  // U+0080 to U+009F
		}
		return text;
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

	/// "#rrggbb" as 0xRRGGBB; nothing if it is not one
	std::optional<std::uint32_t> parseColour(std::string const& text) {
		if (text.size() != 7 || text[0] != '#' || text.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) return std::nullopt;
		return static_cast<std::uint32_t>(std::stoul(text.substr(1), nullptr, 16));
	}

	// Colours are compared in OKLab (Björn Ottosson's perceptual colour space), as Net Mike does: there the distance
	// between two colours follows how different they look, from about 0.02 (just noticeable) to 1 (black and white)
	using Lab = std::array<double, 3>;
	Lab oklab(std::uint32_t rgb) {
		auto linear = [](std::uint32_t c) { double const v = c / 255.0; return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
		double const r = linear(rgb >> 16 & 0xFF), g = linear(rgb >> 8 & 0xFF), b = linear(rgb & 0xFF);
		double const l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
		double const m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
		double const s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
		return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
		  0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
	}
	double distance(Lab const& a, Lab const& b) { return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]); }
	double distance(std::uint32_t a, std::uint32_t b) { return distance(oklab(a), oklab(b)); }

	/// How far apart two microphones' colours must be (red and crimson, 0.077, are too close; the page's bright
	/// colours are all at least this far apart)
	constexpr double kMinDistance = 0.1;

	/// The colour a phone asked for, if it is far enough from every colour in taken; else the nearest one that is, on a
	/// grid of every fifth sRGB level. "Nearest" counts a change of hue three times as much as one of lightness or
	/// saturation, so that red beside red becomes a darker red rather than an orange. If none is far enough from them
	/// all (there are too many), the one farthest from its nearest.
	std::uint32_t distinctColour(std::uint32_t wanted, std::vector<std::uint32_t> const& taken) {
		std::vector<Lab> others;
		for (auto rgb: taken) others.push_back(oklab(rgb));
		auto nearestOther = [&](Lab const& lab) {
			double nearest = 1e9;
			for (auto const& other: others) nearest = std::min(nearest, distance(lab, other));
			return nearest;
		};
		Lab const target = oklab(wanted);
		if (nearestOther(target) >= kMinDistance) return wanted;
		auto stray = [&target](Lab const& to) {
			double const dL = to[0] - target[0], dC = std::hypot(to[1], to[2]) - std::hypot(target[1], target[2]);
			double const da = to[1] - target[1], db = to[2] - target[2];
			double const dH2 = std::max(0.0, da * da + db * db - dC * dC);  // The rest of the a,b difference is hue
			return dL * dL + dC * dC + 9.0 * dH2;
		};
		std::uint32_t best = wanted, farthest = wanted;
		double bestStray = 1e9, farthestNearest = nearestOther(target);
		for (std::uint32_t r = 0; r <= 255; r += 5) {
			for (std::uint32_t g = 0; g <= 255; g += 5) {
				for (std::uint32_t b = 0; b <= 255; b += 5) {
					std::uint32_t const rgb = r << 16 | g << 8 | b;
					Lab const lab = oklab(rgb);
					double const nearest = nearestOther(lab);
					if (nearest >= kMinDistance) {
						if (double const d = stray(lab); d < bestStray) { bestStray = d; best = rgb; }
					} else if (nearest > farthestNearest) { farthestNearest = nearest; farthest = rgb; }
				}
			}
		}
		return bestStray < 1e9 ? best : farthest;
	}

	/// The colours the page offers, which the slots' own come from too. The bright ones are each at least kMinDistance
	/// from the others (full saturation, hues picked in steps of that), so that any two of them are given as chosen;
	/// the pastel ones (40 % saturation) are closer, though plainly different side by side.
	struct NamedColour {
		char const* name;
		std::uint32_t rgb;
	};
	constexpr NamedColour kBright[] = {
		{"Red", 0xff0000}, {"Red orange", 0xff6600}, {"Orange", 0xff9900}, {"Amber", 0xffc800}, {"Yellow", 0xfff200},
		{"Lime", 0xaeff00}, {"Green", 0x00ff84}, {"Aquamarine", 0x00ffd4}, {"Cyan", 0x00e5ff}, {"Sky blue", 0x00bfff},
		{"Azure", 0x0099ff}, {"Blue", 0x006fff}, {"Deep blue", 0x003cff}, {"Indigo", 0x6200ff}, {"Violet", 0x9500ff},
		{"Purple", 0xc800ff}, {"Magenta", 0xfb00ff}, {"Hot pink", 0xff00bb}, {"Rose", 0xff0077},
	};
	constexpr NamedColour kPastel[] = {
		{"Pastel red", 0xff9999}, {"Peach", 0xffb299}, {"Apricot", 0xffca99}, {"Butter", 0xffe299}, {"Lemon", 0xfffa99},
		{"Pastel lime", 0xcfff99}, {"Mint", 0x99ffb6}, {"Pastel aqua", 0x99ffe4}, {"Pastel cyan", 0x99f1ff},
		{"Baby blue", 0x99daff}, {"Cornflower", 0x99c2ff}, {"Periwinkle", 0x99aaff}, {"Lavender", 0xbd99ff},
		{"Lilac", 0xe499ff}, {"Pastel pink", 0xff99e2},
	};
	std::vector<std::uint32_t> palette() {
		std::vector<std::uint32_t> all;
		for (auto const& c: kBright) all.push_back(c.rgb);
		for (auto const& c: kPastel) all.push_back(c.rgb);
		return all;
	}

	/// The colour to suggest to a phone whose slot's own is base: that, if it is distinct from every colour in taken;
	/// else the colour of the palette nearest to it that is; else the nearest colour that is (distinctColour()).
	std::uint32_t suggestColour(std::uint32_t base, std::vector<std::uint32_t> const& taken) {
		auto distinct = [&taken](std::uint32_t rgb) {
			return std::all_of(taken.begin(), taken.end(), [rgb](std::uint32_t other) { return distance(rgb, other) >= kMinDistance; });
		};
		if (distinct(base)) return base;
		std::optional<std::uint32_t> best;
		for (auto rgb: palette())
			if (distinct(rgb) && (!best || distance(rgb, base) < distance(*best, base))) best = rgb;
		return best ? *best : distinctColour(base, taken);
	}

	/// A colour for each of n slots, for a phone that asks for none: from the palette, each as far as can be from the
	/// others, from grey and from the reserved ones (the wired microphones')
	std::vector<std::uint32_t> pickColours(std::size_t n, std::vector<std::uint32_t> reserved) {
		std::vector<std::uint32_t> const candidates = palette();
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

	/// Whether it is a certificate that is still good for kRenewDays, and not one that Performous made when its own were
	/// certificate authorities: a phone that was told to trust one of those would trust it for every website
	bool usable(std::string const& certPem) {
		std::unique_ptr<BIO, decltype(&BIO_free)> bio(BIO_new_mem_buf(certPem.data(), static_cast<int>(certPem.size())), BIO_free);
		std::unique_ptr<X509, decltype(&X509_free)> cert(PEM_read_bio_X509(bio.get(), nullptr, nullptr, nullptr), X509_free);
		int days = 0, seconds = 0;  // From now until it expires
		if (!cert || !ASN1_TIME_diff(&days, &seconds, nullptr, X509_get0_notAfter(cert.get())) || days < kRenewDays) return false;
		auto const* const subject = X509_get_subject_name(cert.get());
		int const at = X509_NAME_get_index_by_NID(subject, NID_commonName, -1);
		if (at < 0) return true;
		auto const* const name = X509_NAME_ENTRY_get_data(X509_NAME_get_entry(subject, at));
		std::string const text(reinterpret_cast<char const*>(ASN1_STRING_get0_data(name)), static_cast<std::size_t>(ASN1_STRING_length(name)));
		return text != kCertName || X509_check_ca(cert.get()) == 0;
	}

	/// A new self-signed certificate for these names (subjectAltName: "IP:192.168.1.2,DNS:name.local")
	Pem makeCertificate(std::string const& names) {
		auto check = [](bool ok, char const* what) { if (!ok) throw std::runtime_error(std::string("making the certificate: ") + what); };
		char const* const curve = "P-256";  // EVP_EC_gen is a macro that clang warns about when given a literal
		std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(EVP_EC_gen(curve), EVP_PKEY_free);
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
		std::unique_ptr<X509_NAME, decltype(&X509_NAME_free)> name(X509_NAME_new(), X509_NAME_free);
		check(name && X509_NAME_add_entry_by_txt(name.get(), "CN", MBSTRING_ASC, reinterpret_cast<unsigned char const*>(kCertName), -1, -1, 0)
		  && X509_set_subject_name(cert.get(), name.get()) && X509_set_issuer_name(cert.get(), name.get()), "name");
		// Not a certificate authority (CA:FALSE), so that its key can never vouch for another website
		X509V3_CTX ctx;
		X509V3_set_ctx_nodb(&ctx);
		X509V3_set_ctx(&ctx, cert.get(), cert.get(), nullptr, nullptr, 0);
		for (auto const& [nid, value]: {std::pair<int, std::string>{NID_subject_key_identifier, "hash"}, {NID_authority_key_identifier, "keyid:always"},
		  {NID_basic_constraints, "critical,CA:FALSE"}, {NID_subject_alt_name, names}}) {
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
		if (readText(dir / "names.txt") == names && !pem.key.empty() && usable(pem.cert)) return pem;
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

	/// The connections that have not joined with the code: pages being loaded, and strangers. Each takes up one of the
	/// server's threads, so one address may only have kMaxNewcomers of them. They are counted from the start of the TLS
	/// handshake, the first that cpp-httplib lets us see of them, until they join or end.
	class Newcomers {
	  public:
		/// Counts the connections of a server, which must not outlive this
		void watch(SSL_CTX* ctx) {
			SSL_CTX_set_ex_data(ctx, serverIndex(), this);
			SSL_CTX_set_info_callback(ctx, [](SSL const* ssl, int where, int) {
				if (!(where & SSL_CB_HANDSHAKE_START) || SSL_get_ex_data(ssl, connectionIndex())) return;
				auto* const self = static_cast<Newcomers*>(SSL_CTX_get_ex_data(SSL_get_SSL_CTX(ssl), serverIndex()));
				SSL_set_ex_data(const_cast<SSL*>(ssl), connectionIndex(), self);
				self->add(ssl);
			});
		}
		/// It has joined with the code, so it no longer counts
		void joined(SSL const* ssl) { remove(ssl); }
		/// Disconnects those that have taken too long
		void endOverdue() {
			std::lock_guard<std::mutex> l(m_mutex);
			for (auto const& [ssl, c]: m_connections) if (nowUs() - c.since > kNewcomerUs) end(c.socket);
		}

	  private:
		struct Connection {
			socket_t socket;
			std::uint32_t address;
			std::int64_t since;
		};
		static int serverIndex() {
			static int const index = SSL_CTX_get_ex_new_index(0, nullptr, nullptr, nullptr, nullptr);
			return index;
		}
		static int connectionIndex() {
			// Its last argument is called when a connection is freed, which is before its socket is closed
			static int const index = SSL_get_ex_new_index(0, nullptr, nullptr, nullptr, [](void* ssl, void* self, CRYPTO_EX_DATA*, int, long, void*) {
				if (self) static_cast<Newcomers*>(self)->remove(static_cast<SSL const*>(ssl));
			});
			return index;
		}
		/// The thread that has the connection then finds it closed, and lets it go
		static void end(socket_t socket) {
#ifdef _WIN32
			::shutdown(socket, SD_BOTH);
#else
			::shutdown(socket, SHUT_RDWR);
#endif
		}
		void add(SSL const* ssl) {
			auto const socket = static_cast<socket_t>(SSL_get_fd(ssl));
			sockaddr_in peer{};  // The server listens on IPv4
			socklen_t size = sizeof peer;
			if (getpeername(socket, reinterpret_cast<sockaddr*>(&peer), &size) != 0) return end(socket);
			std::uint32_t const address = peer.sin_addr.s_addr;
			std::lock_guard<std::mutex> l(m_mutex);
			auto const same = std::count_if(m_connections.begin(), m_connections.end(), [address](auto const& c) { return c.second.address == address; });
			if (static_cast<std::size_t>(same) >= kMaxNewcomers) return end(socket);
			m_connections[ssl] = Connection{socket, address, nowUs()};
		}
		void remove(SSL const* ssl) {
			std::lock_guard<std::mutex> l(m_mutex);
			m_connections.erase(ssl);
		}

		std::mutex m_mutex;
		std::map<SSL const*, Connection> m_connections;
	};

	/// The server's threads. Each new connection first ends the newcomers that have taken too long, which makes room.
	class Threads: public httplib::TaskQueue {
	  public:
		explicit Threads(Newcomers& newcomers): m_newcomers(newcomers) {}
		bool enqueue(std::function<void()> connection) override {
			m_newcomers.endOverdue();
			return m_pool.enqueue(std::move(connection));
		}
		void shutdown() override { m_pool.shutdown(); }

	  private:
		Newcomers& m_newcomers;
		httplib::ThreadPool m_pool{4, kMaxThreads, kMaxQueued};
	};

	/// Limits what those who have not joined add to the log, so that they cannot push everything else out of it
	class StrangerLog {
	  public:
		/// Whether another line may be logged
		bool allow() {
			std::lock_guard<std::mutex> l(m_mutex);
			auto const now = nowUs();
			if (now - m_since > 60'000'000) { m_since = now; m_lines = 0; }
			if (++m_lines == kMaxStrangerLines + 1)
				SpdLogger::notice(LogSystem::WEBSERVER, "Web microphones: too many messages from pages that have not joined: leaving out the rest of this minute's");
			return m_lines <= kMaxStrangerLines;
		}

	  private:
		std::mutex m_mutex;
		std::int64_t m_since = nowUs();
		int m_lines = 0;
	};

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

		/// How many slots, and the colour of each for a phone that asks for none; and the colours that no phone may
		/// come close to (the wired microphones' and grey). A phone in a slot that goes is disconnected.
		void setSlots(std::vector<std::uint32_t> colours, std::vector<std::uint32_t> reserved) {
			std::lock_guard<std::mutex> l(m_mutex);
			m_colours = std::move(colours);
			m_reserved = std::move(reserved);
		}
		/// Whether a song is being sung or practised: until it is over, no phone has to give up its slot
		void setSinging(bool singing) { m_singing = singing; }
		/// The colour of each slot's phone; nothing for a slot without one
		std::vector<std::optional<std::uint32_t>> connected() {
			std::lock_guard<std::mutex> l(m_mutex);
			std::vector<std::optional<std::uint32_t>> result;
			for (std::size_t slot = 0; slot < m_colours.size(); ++slot)
				result.push_back(m_slots[slot].owner != 0 ? m_slots[slot].colour : std::nullopt);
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
			m_newcomers.watch(static_cast<SSL_CTX*>(http->tls_context()));
			http->new_task_queue = [this] { return new Threads(m_newcomers); };
			http->set_payload_max_length(kMaxMessage);
			// Each WebSocket frame goes out in two writes (header, payload): without this, the second waits for the
			// phone's delayed acknowledgement of the first, up to 40 ms
			http->set_tcp_nodelay(true);
			http->Get("/", [](httplib::Request const&, httplib::Response& res) { serve(res, "mic.html", "text/html; charset=utf-8"); });
			http->Get("/mic.css", [](httplib::Request const&, httplib::Response& res) { serve(res, "mic.css", "text/css"); });
			for (char const* script: {"mic-early.js", "mic.js", "mic-worklet.js"})
				http->Get(std::string("/") + script, [script](httplib::Request const&, httplib::Response& res) { serve(res, script, "text/javascript"); });
			http->set_post_routing_handler([](httplib::Request const& req, httplib::Response& res) { protect(req, res); });
			// Problems that the page finds before it has a connection
			http->Post("/report", [this](httplib::Request const& req, httplib::Response& res) {
				if (m_strangerLog.allow()) SpdLogger::info(LogSystem::WEBSERVER, "Web microphone page at {}: {}", req.remote_addr, printable(req.body.substr(0, 2000)));
				res.status = 204;
			});
			// The colours the page offers, and the one this phone would be given: {"code":C,"phone":ID} ->
			// {"bright":[[name,"#rrggbb"],...],"pastel":[...],"colour":"#rrggbb"}, without colour while every slot is taken
			http->Post("/suggest", [this](httplib::Request const& req, httplib::Response& res) {
				auto const m = nlohmann::json::parse(req.body, nullptr, false);
				auto text = [&m](char const* key) { return m.is_object() && m.contains(key) && m[key].is_string() ? m[key].get<std::string>() : std::string(); };
				if (!sameCode(text("code"), m_code)) {
					res.status = 403;
					return;
				}
				res.set_content(suggestion(text("phone")).dump(), "application/json");
				res.set_header("Cache-Control", "no-store");
			});
			http->WebSocket("/mic", [this](httplib::Request const&, httplib::ws::WebSocket& ws) { handle(ws); });
			return http;
		}

		struct Slot {
			std::uint64_t owner = 0;  ///< The connection that holds it; 0 for none
			std::string phone;        ///< The phone's own id, which it keeps
			std::optional<std::uint32_t> colour;  ///< What it shows in; nothing until it has been chosen
			double freq = 0.0, db = -200.0;
			std::int64_t heardUs = 0;  ///< When that pitch came
			std::int64_t sangUs = 0;   ///< When a note last came, or the phone joined
		};

		/// Tells the browser what the page may do, in case someone finds a way to put something of theirs in it: run and
		/// load only this server's files, connect only to this server, and not be shown inside another page. (Not
		/// Strict-Transport-Security: with it, browsers do not let anyone accept our own certificate.)
		static void protect(httplib::Request const& req, httplib::Response& res) {
			// Older Safari does not count wss: as 'self', so it is named too. The browser says what this server is called.
			std::string host = req.get_header_value("Host");
			if (host.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:[]") != std::string::npos) host.clear();
			res.set_header("Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'"
			  + (host.empty() ? "" : " wss://" + host) + "; base-uri 'none'; form-action 'none'; frame-ancestors 'none'");
			res.set_header("X-Frame-Options", "DENY");  // For browsers that do not know frame-ancestors
			res.set_header("X-Content-Type-Options", "nosniff");
			res.set_header("Referrer-Policy", "no-referrer");
			res.set_header("Cross-Origin-Opener-Policy", "same-origin");
			res.set_header("Cross-Origin-Resource-Policy", "same-origin");
			res.set_header("Permissions-Policy", "microphone=(self), screen-wake-lock=(self), camera=(), geolocation=()");
		}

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
		/// timed out), else the one it last had if that is free, else the first free one, else that of the phone that
		/// has been idle the longest (idleSlot()), which is then disconnected.
		std::optional<std::size_t> take(std::string const& phone, std::uint64_t connection) {
			std::lock_guard<std::mutex> l(m_mutex);
			auto const found = slotFor(phone);
			if (!found) return std::nullopt;
			if (Slot const& s = m_slots[*found]; s.owner != 0 && (phone.empty() || s.phone != phone)) m_gaveWay.insert(s.owner);
			m_slots[*found] = Slot{connection, phone, std::nullopt};
			m_slots[*found].sangUs = nowUs();
			if (phone.empty()) return found;
			if (m_lastSlot.size() >= kMaxPhones && !m_lastSlot.contains(phone)) {  // Forget those that are not here now
				std::erase_if(m_lastSlot, [this](auto const& last) {
					return std::none_of(m_slots.begin(), m_slots.end(), [&last](Slot const& s) { return s.owner != 0 && s.phone == last.first; });
				});
			}
			m_lastSlot[phone] = *found;
			return found;
		}
		/// The slot that take() would give a phone (m_mutex held)
		std::optional<std::size_t> slotFor(std::string const& phone) const {
			std::optional<std::size_t> found;
			for (std::size_t slot = 0; slot < m_colours.size() && !found && !phone.empty(); ++slot)
				if (m_slots[slot].owner != 0 && m_slots[slot].phone == phone) found = slot;
			if (auto it = m_lastSlot.find(phone); !found && it != m_lastSlot.end() && it->second < m_colours.size() && m_slots[it->second].owner == 0)
				found = it->second;
			for (std::size_t slot = 0; slot < m_colours.size() && !found; ++slot) if (m_slots[slot].owner == 0) found = slot;
			return found ? found : idleSlot();
		}
		/// When every slot is taken: the one that no one has sung into for longest, if that is more than kIdleUs, and
		/// not during a song (m_mutex held)
		std::optional<std::size_t> idleSlot() const {
			if (m_singing || m_colours.empty()) return std::nullopt;
			auto const end = m_slots.begin() + static_cast<std::ptrdiff_t>(m_colours.size());
			auto const idlest = std::min_element(m_slots.begin(), end, [](Slot const& a, Slot const& b) { return a.sangUs < b.sangUs; });
			if (nowUs() - idlest->sangUs <= kIdleUs) return std::nullopt;
			return static_cast<std::size_t>(idlest - m_slots.begin());
		}
		/// The colours of every slot's phone but one's, and the reserved ones (m_mutex held)
		std::vector<std::uint32_t> takenBesides(std::size_t slot) const {
			std::vector<std::uint32_t> taken = m_reserved;
			for (std::size_t other = 0; other < m_colours.size(); ++other)
				if (other != slot && m_slots[other].owner != 0 && m_slots[other].colour) taken.push_back(*m_slots[other].colour);
			return taken;
		}
		/// What /suggest answers
		nlohmann::json suggestion(std::string const& phone) {
			std::optional<std::uint32_t> base;
			std::vector<std::uint32_t> taken;
			{
				std::lock_guard<std::mutex> l(m_mutex);
				if (auto const slot = slotFor(phone)) {
					base = m_colours[*slot];
					taken = takenBesides(*slot);
				}
			}
			auto list = [](auto const& colours) {
				auto result = nlohmann::json::array();
				for (auto const& c: colours) result.push_back({c.name, formatColour(c.rgb)});
				return result;
			};
			nlohmann::json result{{"bright", list(kBright)}, {"pastel", list(kPastel)}};
			if (base) result["colour"] = formatColour(suggestColour(*base, taken));
			return result;
		}
		bool owns(std::size_t slot, std::uint64_t connection) {
			std::lock_guard<std::mutex> l(m_mutex);
			return slot < m_colours.size() && m_slots[slot].owner == connection;
		}
		void release(std::size_t slot, std::uint64_t connection) {
			std::lock_guard<std::mutex> l(m_mutex);
			if (m_slots[slot].owner == connection) m_slots[slot] = Slot{};
			m_gaveWay.erase(connection);
		}
		/// Whether the connection lost its slot to another phone, because it was idle
		bool gaveWay(std::uint64_t connection) {
			std::lock_guard<std::mutex> l(m_mutex);
			return m_gaveWay.contains(connection);
		}
		void setPitch(std::size_t slot, std::uint64_t connection, double freq, double db) {
			std::lock_guard<std::mutex> l(m_mutex);
			Slot& s = m_slots[slot];
			if (s.owner != connection) return;
			s.freq = freq;
			s.db = db;
			s.heardUs = nowUs();
			if (freq > 0.0) s.sangUs = s.heardUs;
		}
		std::size_t slotCount() {
			std::lock_guard<std::mutex> l(m_mutex);
			return m_colours.size();
		}
		/// Gives a slot's phone the colour it asked for, or the nearest that is distinct from the other microphones'
		/// (none asked for: the one suggestColour() offers); nothing if the phone no longer holds the slot.
		/// m_colourMutex keeps two phones from being given the same colour at once, while m_mutex is held only briefly:
		/// the search takes some 25 ms, and tone() must not wait for it.
		std::optional<std::uint32_t> colour(std::size_t slot, std::uint64_t connection, std::optional<std::uint32_t> wanted) {
			std::lock_guard<std::mutex> c(m_colourMutex);
			std::vector<std::uint32_t> taken;
			std::uint32_t own = 0;
			{
				std::lock_guard<std::mutex> l(m_mutex);
				if (slot >= m_colours.size() || m_slots[slot].owner != connection) return std::nullopt;
				own = m_colours[slot];
				taken = takenBesides(slot);
			}
			// None asked for: what /suggest offered
			std::uint32_t const given = wanted ? distinctColour(*wanted & 0xFFFFFF, taken) : suggestColour(own, taken);
			std::lock_guard<std::mutex> l(m_mutex);
			if (slot >= m_colours.size() || m_slots[slot].owner != connection) return std::nullopt;
			m_slots[slot].colour = given;
			return given;
		}

		/// One phone's connection, from its hello until it goes. It sends text (JSON) messages:
		///   {"t":"hello","code":C,"name":N,"phone":ID,"colour":"#rrggbb"}, first (colour optional: the slot's own without);
		///     it is answered {"t":"welcome","slot":S,"slots":N,"colour":"#rrggbb"}, the colour given (the one asked for, or
		///     the nearest distinct from the other microphones'), or {"t":"error","msg":M,"final":B} (final: do not try
		///     again; "wrongCode":true: it needs the new code), and then closed. The same error, with "idle":true, can come
		///     later, if another phone needed its slot
		///   {"t":"colour","colour":"#rrggbb"}, to change colour; answered {"t":"colour","colour":"#rrggbb"}, the colour given.
		///     Performous shows it once no one is singing.
		///   {"t":"pong","id":I,"t1":T} to each {"t":"ping","id":I,"t1":T}, which come every 500 ms
		///   {"t":"state","muted":B}, {"t":"log","msg":M}
		/// and binary pitch packets: u8 1, u8 1, u16 n, u32 first frame's number, then n frames of i64 capture time (µs),
		/// f32 frequency (Hz, 0 for none), f32 level (dB); little-endian. Only the newest frame is used.
		void handle(httplib::ws::WebSocket& ws) {
			using httplib::ws::ReadResult;
			std::uint64_t const connection = ++m_connections;
			std::string const peer = ws.request().remote_addr;
			// Reading waits only briefly, so that the checks and pings below the messages get their turn
			ws.set_read_timeout(0, kReadUs);
			std::optional<std::size_t> slot;
			std::string name, message;
			std::int64_t const start = nowUs();
			std::int64_t heard = start, nextPing = heard, nextStats = heard + kStatsUs, rttUs = -1;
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
				if (result == ReadResult::Fail || message.size() > kMaxMessage) break;
				// Connected without saying hello: not one of our pages
				if (!slot && now - start > kHelloUs) break;
				if (result == ReadResult::Text || result == ReadResult::Binary) heard = now;
				// A text message. Its fields can be missing or of any type: this may be anyone on the network
				if (result == ReadResult::Text) {
					auto const m = nlohmann::json::parse(message, nullptr, false);
					std::string const type = m.is_object() && m.contains("t") && m["t"].is_string() ? m["t"].get<std::string>() : "";
					auto text = [&](char const* key) { return m.contains(key) && m[key].is_string() ? m[key].get<std::string>() : std::string(); };
					if (type == "hello" && !slot) {
						if (!sameCode(text("code"), m_code)) {
							if (m_strangerLog.allow()) SpdLogger::notice(LogSystem::WEBSERVER, "Web microphone at {}: wrong code", peer);
							ws.send(nlohmann::json{{"t", "error"}, {"msg", "Wrong code: Performous has a new one each time it starts. Scan it again, or open the address it shows"}, {"final", true}, {"wrongCode", true}}.dump());
							ws.close();
							break;
						}
						name = cleanName(text("name"));
						slot = take(text("phone").substr(0, kMaxPhoneId), connection);
						if (!slot) {
							refuse(fmt::format("All {} microphones are in use", slotCount()), false);
							break;
						}
						m_newcomers.joined(static_cast<SSL const*>(ws.request().ssl));
						auto const wanted = parseColour(text("colour"));
						auto const given = colour(*slot, connection, wanted);
						if (!given) continue;  // Its slot has gone already: refused below
						std::string const shown = formatColour(*given);
						ws.send(nlohmann::json{{"t", "welcome"}, {"slot", *slot + 1}, {"slots", slotCount()}, {"colour", shown}}.dump());
						SpdLogger::notice(LogSystem::AUDIO, "Network Player \"{}\" joined the game (web microphone {}, {}{}, at {})", name, *slot + 1,
						  shown, wanted && *wanted != *given ? fmt::format(", asked for {}", formatColour(*wanted)) : "", peer);
					} else if (type == "colour" && slot) {
						auto const wanted = parseColour(text("colour"));
						if (!wanted) continue;
						if (auto const given = colour(*slot, connection, wanted)) {
							ws.send(nlohmann::json{{"t", "colour"}, {"colour", formatColour(*given)}}.dump());
							SpdLogger::info(LogSystem::AUDIO, "Network Player \"{}\": colour {}{}", name, formatColour(*given),
							  *wanted != *given ? fmt::format(" (asked for {})", formatColour(*wanted)) : "");
						}
					} else if (type == "pong" && m.contains("t1") && m["t1"].is_number_integer()) {
						// Sent since this connection started, or it is none of ours
						if (auto const sent = m["t1"].get<std::int64_t>(); sent >= start && sent <= now) rttUs = now - sent;
					} else if (type == "state" && slot) {
						bool const muted = m.contains("muted") && m["muted"].is_boolean() && m["muted"].get<bool>();
						SpdLogger::info(LogSystem::AUDIO, "Network Player \"{}\": microphone {}", name, muted ? "muted" : "on");
						if (muted) setPitch(*slot, connection, 0.0, -200.0);
					} else if (type == "log" && slot) {
						SpdLogger::debug(LogSystem::WEBSERVER, "Web microphone {} page: {}", *slot + 1, printable(text("msg").substr(0, 500)));
					}
				} else if (result == ReadResult::Binary && slot) {
					// A pitch packet, ignored unless its length is right for the number of frames it says it has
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
				// Every time round, message or not: has this phone gone silent, or lost its slot?
				if (now - heard > kSilentUs) {
					SpdLogger::info(LogSystem::WEBSERVER, "Web microphone at {}: nothing for {} s", peer, kSilentUs / 1'000'000);
					break;
				}
				if (!slot) continue;
				if (gaveWay(connection)) {
					SpdLogger::notice(LogSystem::AUDIO, "Network Player \"{}\" was idle, and gave web microphone {} to another phone", name, *slot + 1);
					ws.send(nlohmann::json{{"t", "error"}, {"msg", "No one was singing into this phone, so another one was given its microphone"}, {"final", true}, {"idle", true}}.dump());
					ws.close();
					break;
				}
				if (!owns(*slot, connection)) {
					// Its slot was removed (fewer microphones now), or the same phone connected again
					refuse("This microphone has gone from Performous", false);
					break;
				}
				// The page answers these, which measures the round trip and shows that it is still there
				if (now >= nextPing) {
					ws.send(nlohmann::json{{"t", "ping"}, {"id", ++pings}, {"t1", now}}.dump());
					nextPing = now + kPingUs;
				}
				// How the connection has done since the last time, for the page's Pitch popup and the log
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

		Newcomers m_newcomers;  ///< Outlives m_http, which reports its connections to it
		StrangerLog m_strangerLog;
		std::unique_ptr<httplib::SSLServer> m_http;
		std::string const m_code;
		int m_port = 0;
		std::thread m_thread;
		std::atomic<bool> m_stopping{false};
		std::atomic<bool> m_singing{false};
		std::atomic<std::uint64_t> m_connections{0};
		std::mutex m_colourMutex;  ///< Held while giving a phone its colour: see colour()
		std::mutex m_mutex;  ///< Guards what follows
		std::array<Slot, kMaxSlots> m_slots;
		std::set<std::uint64_t> m_gaveWay;  ///< Connections whose slot went to another phone, until they have been told
		std::vector<std::uint32_t> m_colours;  ///< Of each slot that there is now, for a phone that asks for none
		std::vector<std::uint32_t> m_reserved;  ///< The wired microphones' colours, and grey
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
		std::vector<std::uint32_t> colours;   ///< Each slot's, for a phone that asks for none
		std::vector<std::optional<std::uint32_t>> connected;  ///< Each slot's phone's colour, when the microphones last got theirs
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
	/// its phone's while it has one (distinct from all the others, and from the greys), else grey (each a little different, so that no two have the same name). If
	/// there are as many as before, only their names change, which is safe on any screen; else they are all replaced,
	/// which is only safe in the main menu.
	void syncAnalyzers(Audio& audio, std::vector<std::optional<std::uint32_t>> const& connected) {
		auto& analyzers = audio.analyzers();
		std::vector<std::string> current, ids;
		for (auto const& a: analyzers) if (a.isRemote()) current.push_back(a.getId());
		for (std::size_t slot = 0; slot < connected.size(); ++slot)
			ids.push_back(formatColour(connected[slot].value_or(kNoPhoneColour + 0x010101 * static_cast<std::uint32_t>(slot))));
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
		syncAnalyzers(audio, {});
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
			syncAnalyzers(audio, {});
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
		auto forbidden = reserved;
		forbidden.push_back(kNoPhoneColour);
		s.server->setSlots(s.colours, std::move(forbidden));
	}
	s.connected = s.server->connected();
	syncAnalyzers(audio, s.connected);
	announce(s, count);
}

void updateColours(Audio& audio) {
	State& s = state();
	if (!s.server) return;
	s.server->setSinging(audio.isSinging());
	if (audio.isSinging()) return;
	auto connected = s.server->connected();
	if (connected == s.connected) return;
	// After an audio restart ours are missing until the main menu: it adds them, in the right colours
	auto const& analyzers = audio.analyzers();
	auto const ours = std::count_if(analyzers.begin(), analyzers.end(), [](Analyzer const& a) { return a.isRemote(); });
	if (static_cast<std::size_t>(ours) != s.slots) return;
	syncAnalyzers(audio, connected);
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
