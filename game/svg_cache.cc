#include "svg_cache.hh"
#include "fs.hh"
#include "graphic/window.hh"
#include "util.hh"

#include <fmt/format.h>

namespace svgCache {
	fs::path constructSVGCacheFileName(fs::path const& svgfilename, float factor){
		std::string cache_basename = fmt::format("{}.cache_{:.1f}@{:.0f}x.premul.png", svgfilename.filename().string(), factor, Window::hiDPIScale());
		fs::path relativePath = fs::relative(svgfilename.parent_path(), PathCache::getShareDir());

		fs::path premulPath{PathCache::getCacheDir() / "misc" / relativePath / cache_basename};

		return premulPath;
	}
}
