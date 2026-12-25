#include "xml.hh"

#include <fstream>

/// @file
/// Implementation of the pugixml wrapper.

namespace xml {
	pugi::xml_parse_result loadFile(pugi::xml_document& doc, fs::path const& path, unsigned options) {
		return doc.load_file(path.c_str(), options);
	}

	pugi::xml_parse_result loadString(pugi::xml_document& doc, std::string_view content, unsigned options) {
		return doc.load_buffer(content.data(), content.size(), options, pugi::encoding_utf8);
	}

	bool saveFile(pugi::xml_document const& doc, fs::path const& path) {
		return doc.save_file(path.c_str(), "  ", pugi::format_default, pugi::encoding_utf8);
	}

	std::string parseError(pugi::xml_parse_result const& result) {
		return std::string(result.description());
	}

	std::size_t lineNumber(fs::path const& file, pugi::xml_node const& node) {
		auto const offset = node.offset_debug();
		if (offset < 0) {
			return 0;
		}
		std::ifstream in(file, std::ios::binary);
		if (!in.is_open()) {
			return 0;
		}
		std::size_t line = 1;
		std::size_t remaining = static_cast<std::size_t>(offset);
		char ch = '\0';
		while (remaining > 0 && in.get(ch)) {
			if (ch == '\n') {
				++line;
			}
			--remaining;
		}
		return line;
	}

	std::string name(pugi::xml_node const& node) {
		return std::string(node.name());
	}

	std::string_view localName(std::string_view tagName) {
		auto const colon = tagName.find(':');
		return colon == std::string_view::npos ? tagName : tagName.substr(colon + 1);
	}

	std::string_view localName(pugi::xml_node const& node) {
		return localName(std::string_view(node.name()));
	}

	NodeSet selectNodes(pugi::xml_node const& node, std::string const& xpath) {
		NodeSet result;
		auto const selected = node.select_nodes(xpath.c_str());
		result.reserve(selected.size());
		for (auto const& match: selected) {
			result.push_back(match.node());
		}
		return result;
	}

	pugi::xml_node selectNode(pugi::xml_node const& node, std::string const& xpath) {
		return node.select_node(xpath.c_str()).node();
	}

	NodeSet childElementsByLocalName(pugi::xml_node const& parent, std::string_view localTag) {
		NodeSet result;
		for (auto child = parent.first_child(); child; child = child.next_sibling()) {
			if (child.type() == pugi::node_element && localName(child) == localTag) {
				result.push_back(child);
			}
		}
		return result;
	}

	bool hasChildElementByLocalName(pugi::xml_node const& parent, std::string_view localTag) {
		for (auto child = parent.first_child(); child; child = child.next_sibling()) {
			if (child.type() == pugi::node_element && localName(child) == localTag) {
				return true;
			}
		}
		return false;
	}

	NodeSet childComments(pugi::xml_node const& parent) {
		NodeSet result;
		for (auto child = parent.first_child(); child; child = child.next_sibling()) {
			if (child.type() == pugi::node_comment) {
				result.push_back(child);
			}
		}
		return result;
	}

	std::string commentText(pugi::xml_node const& comment) {
		return std::string(comment.value());
	}

	std::optional<std::string> getFirstChildText(pugi::xml_node const& elem) {
		for (auto child = elem.first_child(); child; child = child.next_sibling()) {
			if (child.type() == pugi::node_pcdata || child.type() == pugi::node_cdata) {
				return std::string(child.value());
			}
		}
		return std::nullopt;
	}

	std::optional<std::string> findAttribute(pugi::xml_node const& elem, std::string const& attr) {
		auto const a = elem.attribute(attr.c_str());
		if (!a) {
			return std::nullopt;
		}
		return std::string(a.value());
	}

	bool hasAttribute(pugi::xml_node const& elem, std::string const& attr) {
		return !elem.attribute(attr.c_str()).empty();
	}

	std::string getAttribute(pugi::xml_node const& elem, std::string const& attr) {
		auto const value = findAttribute(elem, attr);
		if (!value) {
			throw XMLError(elem, "attribute " + attr + " not found");
		}
		return *value;
	}

	pugi::xml_node createRootElement(pugi::xml_document& doc, std::string const& tagName) {
		auto decl = doc.prepend_child(pugi::node_declaration);
		decl.append_attribute("version").set_value("1.0");
		decl.append_attribute("encoding").set_value("UTF-8");
		auto root = doc.append_child(tagName.c_str());
		if (!root) {
			throw std::runtime_error("Failed to create XML root element " + tagName);
		}
		return root;
	}

	pugi::xml_node addChildElement(pugi::xml_node& parent, std::string const& tagName) {
		auto child = parent.append_child(tagName.c_str());
		if (!child) {
			throw std::runtime_error("Failed to create XML child element " + tagName);
		}
		return child;
	}

	void setAttribute(pugi::xml_node& elem, std::string const& attr, std::string const& value) {
		auto a = elem.attribute(attr.c_str());
		if (!a) {
			a = elem.append_attribute(attr.c_str());
		}
		a.set_value(value.c_str());
	}

	void setText(pugi::xml_node& elem, std::string const& text) {
		elem.text().set(text.c_str());
	}
}
