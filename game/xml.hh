#pragma once

#include "util.hh"

#include <tinyxml2.h>

#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace xml {
	using ElementRef = std::reference_wrapper<tinyxml2::XMLElement const>;
	using ElementSet = std::vector<ElementRef>;
	using CommentRef = std::reference_wrapper<tinyxml2::XMLComment const>;
	using CommentSet = std::vector<CommentRef>;

	struct XMLError {
		XMLError(tinyxml2::XMLElement const& e, std::string msg): elem(e), message(std::move(msg)) {}
		tinyxml2::XMLElement const& elem;
		std::string message;
	};

	inline tinyxml2::XMLError loadFile(tinyxml2::XMLDocument& doc, std::string const& path) {
		return doc.LoadFile(path.c_str());
	}

	inline tinyxml2::XMLError saveFile(tinyxml2::XMLDocument& doc, std::string const& path) {
		return doc.SaveFile(path.c_str());
	}

	inline tinyxml2::XMLError parseMemory(tinyxml2::XMLDocument& doc, std::string const& content) {
		return doc.Parse(content.c_str(), content.size());
	}

	inline std::string errorStr(tinyxml2::XMLDocument const& doc) {
		auto const str = doc.ErrorStr();
		return str ? std::string(str) : std::string();
	}

	inline std::string name(tinyxml2::XMLElement const& elem) {
		auto const n = elem.Name();
		return n ? std::string(n) : std::string();
	}

	/// Strip any XML namespace prefix ("svg:text" -> "text", "text" -> "text").
	inline std::string_view localName(std::string_view tagName) {
		auto const colon = tagName.find(':');
		return colon == std::string_view::npos ? tagName : tagName.substr(colon + 1);
	}

	inline std::string_view localName(tinyxml2::XMLElement const& elem) {
		auto const n = elem.Name();
		return n ? localName(std::string_view(n)) : std::string_view();
	}

	inline std::optional<ElementRef> rootElement(tinyxml2::XMLDocument const& doc) {
		if (auto const root = doc.RootElement()) return std::cref(*root);
		return std::nullopt;
	}

	inline std::optional<ElementRef> firstChildElement(tinyxml2::XMLNode const& parent, std::string const& tagName = {}) {
		auto const child = tagName.empty() ? parent.FirstChildElement() : parent.FirstChildElement(tagName.c_str());
		if (child) return std::cref(*child);
		return std::nullopt;
	}

	inline ElementSet childElements(tinyxml2::XMLNode const& parent, std::string const& tagName = {}) {
		ElementSet result;
		auto const first = tagName.empty() ? parent.FirstChildElement() : parent.FirstChildElement(tagName.c_str());
		for (auto child = first; child; child = tagName.empty() ? child->NextSiblingElement() : child->NextSiblingElement(tagName.c_str())) {
			result.push_back(std::cref(*child));
		}
		return result;
	}

	inline ElementSet childElementsByLocalName(tinyxml2::XMLNode const& parent, std::string_view localTag) {
		ElementSet result;
		for (auto child = parent.FirstChildElement(); child; child = child->NextSiblingElement()) {
			if (localName(*child) == localTag) result.push_back(std::cref(*child));
		}
		return result;
	}

	inline bool hasChildElementByLocalName(tinyxml2::XMLNode const& parent, std::string_view localTag) {
		for (auto child = parent.FirstChildElement(); child; child = child->NextSiblingElement()) {
			if (localName(*child) == localTag) return true;
		}
		return false;
	}

	inline CommentSet childComments(tinyxml2::XMLNode const& parent) {
		CommentSet result;
		for (auto node = parent.FirstChild(); node; node = node->NextSibling()) {
			if (auto const comment = node->ToComment()) result.push_back(std::cref(*comment));
		}
		return result;
	}

	inline std::string commentText(tinyxml2::XMLComment const& comment) {
		auto const val = comment.Value();
		return val ? std::string(val) : std::string();
	}

	/// Returns the first text child's value, or std::nullopt if the element has no text child.
	inline std::optional<std::string> getFirstChildText(tinyxml2::XMLElement const& elem) {
		for (auto child = elem.FirstChild(); child; child = child->NextSibling()) {
			if (auto const text = child->ToText()) {
				auto const val = text->Value();
				return val ? std::string(val) : std::string();
			}
		}
		return std::nullopt;
	}

	inline std::optional<std::string> findAttribute(tinyxml2::XMLElement const& elem, std::string const& attr) {
		if (auto const a = elem.Attribute(attr.c_str())) return std::string(a);
		return std::nullopt;
	}

	inline bool hasAttribute(tinyxml2::XMLElement const& elem, std::string const& attr) {
		return elem.Attribute(attr.c_str()) != nullptr;
	}

	inline std::string getAttribute(tinyxml2::XMLElement const& elem, std::string const& attr) {
		if (auto value = findAttribute(elem, attr)) return *value;
		throw XMLError(elem, "attribute " + attr + " not found");
	}

	template <typename T> bool tryGetAttribute(tinyxml2::XMLElement const& elem, std::string const& attr, T& var) {
		auto const value = findAttribute(elem, attr);
		if (!value) return false;
		try {
			var = sconv<T>(*value);
		} catch (std::exception&) {
			throw XMLError(elem, "attribute " + attr + " value invalid: " + *value);
		}
		return true;
	}

	template <typename Numeric> void parse(MinMax<Numeric>& range, tinyxml2::XMLElement const& elem) {
		tryGetAttribute(elem, "min", range.min);
		tryGetAttribute(elem, "max", range.max);
	}

	inline tinyxml2::XMLElement& createRootElement(tinyxml2::XMLDocument& doc, std::string const& tagName) {
		doc.InsertFirstChild(doc.NewDeclaration());
		auto const root = doc.NewElement(tagName.c_str());
		if (!root) throw std::runtime_error("Failed to create XML root element " + tagName);
		doc.InsertEndChild(root);
		return *root;
	}

	inline tinyxml2::XMLElement& addChildElement(tinyxml2::XMLElement& parent, std::string const& tagName) {
		auto const child = parent.InsertNewChildElement(tagName.c_str());
		if (!child) throw std::runtime_error("Failed to create XML child element " + tagName);
		return *child;
	}

	inline void setAttribute(tinyxml2::XMLElement& elem, std::string const& attr, std::string const& value) {
		elem.SetAttribute(attr.c_str(), value.c_str());
	}

	inline void setText(tinyxml2::XMLElement& elem, std::string const& text) {
		elem.SetText(text.c_str());
	}
}
