#pragma once

/// @file
/// Thin C++17 wrapper over pugixml using value handles, std::optional, and std::string.

#include "fs.hh"
#include "util.hh"

#include <pugixml.hpp>

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xml {
	using NodeSet = std::vector<pugi::xml_node>;

	/// Error tied to a specific XML element (intentionally separate from std::exception).
	struct XMLError {
		XMLError(pugi::xml_node e, std::string msg): elem(e), message(std::move(msg)) {}
		pugi::xml_node elem;
		std::string message;
	};

	pugi::xml_parse_result loadFile(pugi::xml_document& doc, fs::path const& path, unsigned options = pugi::parse_default);
	pugi::xml_parse_result loadString(pugi::xml_document& doc, std::string_view content, unsigned options = pugi::parse_default);
	bool saveFile(pugi::xml_document const& doc, fs::path const& path);
	std::string parseError(pugi::xml_parse_result const& result);
	std::size_t lineNumber(fs::path const& file, pugi::xml_node const& node);

	std::string name(pugi::xml_node const& node);
	std::string_view localName(std::string_view tagName);  ///< Strip any XML namespace prefix.
	std::string_view localName(pugi::xml_node const& node);

	NodeSet selectNodes(pugi::xml_node const& node, std::string const& xpath);
	pugi::xml_node selectNode(pugi::xml_node const& node, std::string const& xpath);

	NodeSet childElementsByLocalName(pugi::xml_node const& parent, std::string_view localTag);
	bool hasChildElementByLocalName(pugi::xml_node const& parent, std::string_view localTag);
	NodeSet childComments(pugi::xml_node const& parent);
	std::string commentText(pugi::xml_node const& comment);
	/// Return the first PCDATA/CDATA child's value, or std::nullopt if the element has no text child.
	std::optional<std::string> getFirstChildText(pugi::xml_node const& elem);

	std::optional<std::string> findAttribute(pugi::xml_node const& elem, std::string const& attr);
	bool hasAttribute(pugi::xml_node const& elem, std::string const& attr);
	std::string getAttribute(pugi::xml_node const& elem, std::string const& attr);

	template <typename T> bool tryGetAttribute(pugi::xml_node const& elem, std::string const& attr, T& var) {
		auto const value = findAttribute(elem, attr);
		if (!value) {
			return false;
		}
		try {
			var = sconv<T>(*value);
		}
		catch (std::exception&) {
			throw XMLError(elem, "attribute " + attr + " value invalid: " + *value);
		}
		return true;
	}

	template <typename Numeric> void parse(MinMax<Numeric>& range, pugi::xml_node const& elem) {
		tryGetAttribute(elem, "min", range.min);
		tryGetAttribute(elem, "max", range.max);
	}

	pugi::xml_node createRootElement(pugi::xml_document& doc, std::string const& tagName);
	pugi::xml_node addChildElement(pugi::xml_node& parent, std::string const& tagName);
	void setAttribute(pugi::xml_node& elem, std::string const& attr, std::string const& value);
	void setText(pugi::xml_node& elem, std::string const& text);
}
