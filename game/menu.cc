#include "menu.hh"

#include "fs.hh"
#include "game.hh"
#include "log.hh"
#include "screen.hh"
#include "graphic/texture.hh"

MenuOption::MenuOption(std::string const& nm, std::string const& comm, MenuImage img):
  type(), value(), newValue(), callback(), image(img), name(nm), comment(comm), namePtr(), commentPtr()
{}

std::string MenuOption::getName() const {
	if (namePtr) return *namePtr;
	if (!name.empty()) return name;
	if (value) return value->getValue();
	return "";
}

std::string MenuOption::getVirtName() const {
	return virtualName.empty() ? std::string() : virtualName;
}

const std::string& MenuOption::getComment() const { return commentPtr ? *commentPtr : comment; }

bool MenuOption::isActive() const {
	if (type == Type::OPEN_SUBMENU && options.empty()) return false;
	if (type == Type::CHANGE_VALUE) {
		if (!value) return false;
		if (value->getType() == "option_list" && value->ol().size() <= 1) return false;
	}
	return true;
}


Menu::Menu(): dimensions(), m_open(true) { clear(); }

MenuOption &Menu::add(MenuOption opt) {
	root_options.emplace_back(std::move(opt));
	clear(true); // Adding resets menu stack
	return root_options.back();
}

void Menu::move(int dir) {
	if (menu_stack.empty()) return;
	// "+ 1 < size" rather than "< size - 1": the latter wraps around for an empty menu
	if (dir > 0 && selection_stack.back() + 1u < menu_stack.back()->size()) ++selection_stack.back();
	else if (dir < 0 && selection_stack.back() > 0) --selection_stack.back();
}

void Menu::select(unsigned sel) {
	if (sel < menu_stack.back()->size()) selection_stack.back() = sel;
}

void Menu::action(Game& game, int dir) {
	if (menu_stack.empty() || menu_stack.back()->empty()) return;  // Nothing selected (current() would throw)
	switch (current().type) {
		case MenuOption::Type::OPEN_SUBMENU: {
			SpdLogger::debug(LogSystem::LOGGER, "Selected menu option={}", current().getName());
			if (current().options.empty()) break;
			menu_stack.push_back(&current().options);
			selection_stack.push_back(0);
			break;
		}
		case MenuOption::Type::CHANGE_VALUE: {
			if (current().value) {
				SpdLogger::debug(LogSystem::LOGGER, "Trying to change value for menu option={}", current().getName());
				if (current().value->getName() == "audio/backend") {
					current().value->setOldValue(current().value->getValue());
				}
				else if (current().value->getName() == "graphic/stereo3d") {
					current().value->setOldValue(current().value->getValue());
				}
				if (dir > 0) ++(*(current().value));
				else if (dir < 0) --(*(current().value));

				if (current().value->getName() == "game/language") {
					auto &value = config["game/language"];
					TranslationEngine::setLanguage(value.getValue(), true);
				} else if (current().value->getName() == "graphic/stereo3d") {
					try {
						SpdLogger::info(LogSystem::OPENGL, "Stereo 3D configuration changed, will reset shaders.");
						game.getWindow().resetShaders();
					} catch (std::exception const& e) {
						SpdLogger::error(LogSystem::OPENGL, "Stereo 3D disabled because shader creation failed. Exception={}", e.what());
						current().value->b() = false; // Disable 3D if shader fails
						throw;
					}
				}
			}
			break;
		}
		case MenuOption::Type::SET_AND_CLOSE:
			SpdLogger::debug(LogSystem::LOGGER, "Selected menu option={}", current().getName());
			if (current().value) *(current().value) = current().newValue;
			[[fallthrough]];  // Continuing to CLOSE_SUBMENU is intentional
		case MenuOption::Type::CLOSE_SUBMENU: {
			closeSubmenu();
			break;
		}
		case MenuOption::Type::ACTIVATE_SCREEN: {
			std::string screen = current().newValue.s();
			SpdLogger::debug(LogSystem::LOGGER, "Entering screen={}...", screen);
			clear();
			if (screen.empty()) game.finished();
			else game.activateScreen(screen);
			break;
		}
		case MenuOption::Type::CALLBACK_FUNCTION: {
			SpdLogger::debug(LogSystem::LOGGER, "Selected menu option={}", current().getName());
			if (current().callback) current().callback();
			break;
		}
	}
}

void Menu::clear(bool save_root) {
	if (!save_root) root_options.clear();
	menu_stack.clear();
	selection_stack.clear();
	menu_stack.push_back(&root_options);
	selection_stack.push_back(0);
}

void Menu::closeSubmenu() {
	if (menu_stack.size() > 1) {
		menu_stack.pop_back();
		selection_stack.pop_back();
	} else close();
}
