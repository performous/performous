#pragma once

class Game;
class Songs;
class RemoteControl;

void updateRemoteSnapshot(RemoteControl& remote, Game& game, Songs& songs);
void processRemoteCommands(RemoteControl& remote, Game& game, Songs& songs);
