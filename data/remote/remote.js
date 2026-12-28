"use strict";

const screenElement = document.querySelector("#screen");
const connectionElement = document.querySelector("#connection");
const songsElement = document.querySelector("#songs");
const playlistElement = document.querySelector("#playlist");
const songCountElement = document.querySelector("#song-count");
const searchElement = document.querySelector("#search");
const toastElement = document.querySelector("#toast");

let stateVersion = 0;
let busy = false;
let searchTimer = 0;
let toastTimer = 0;

function showError(message) {
	toastElement.textContent = message;
	toastElement.classList.add("visible");
	clearTimeout(toastTimer);
	toastTimer = setTimeout(() => toastElement.classList.remove("visible"), 3500);
}

function setConnection(label, className) {
	connectionElement.textContent = label;
	connectionElement.className = `badge ${className}`;
}

function escapeText(value) {
	return String(value);
}

function songItem(song) {
	const item = document.createElement("div");
	item.className = "item";
	const copy = document.createElement("div");
	copy.className = "item-copy";
	const title = document.createElement("strong");
	title.textContent = escapeText(song.title || "Unknown title");
	const artist = document.createElement("span");
	artist.textContent = escapeText(song.artist || "Unknown artist");
	copy.append(title, artist);

	const actions = document.createElement("div");
	actions.className = "item-actions";
	for (const [action, label] of [["queue", "Queue"], ["start", "Start"]]) {
		const button = document.createElement("button");
		button.textContent = label;
		button.classList.toggle("primary", action === "start");
		button.addEventListener("click", () => sendCommand("song", action, song.id));
		actions.append(button);
	}
	item.append(copy, actions);
	return item;
}

function playlistItem(song, index) {
	const item = document.createElement("div");
	item.className = "item";
	const copy = document.createElement("div");
	copy.className = "item-copy";
	const title = document.createElement("strong");
	title.textContent = escapeText(song.title || "Unknown title");
	const artist = document.createElement("span");
	artist.textContent = escapeText(song.artist || "Unknown artist");
	copy.append(title, artist);
	const remove = document.createElement("button");
	remove.className = "small danger";
	remove.textContent = "Remove";
	remove.addEventListener("click", () => sendCommand("playlist", "remove", undefined, index));
	item.append(copy, remove);
	return item;
}

function render(state) {
	stateVersion = state.stateVersion || 0;
	screenElement.textContent = state.screen ? `Screen: ${state.screen}${state.paused ? " · paused" : ""}` : "Starting…";
	songCountElement.textContent = state.songCount ? `(${state.songCount})` : "";
	songsElement.replaceChildren(...(state.songs || []).map(songItem));
	playlistElement.replaceChildren(...(state.playlist || []).map(playlistItem));
}

async function refresh(force = false) {
	if (busy && !force) return;
	try {
		const response = await fetch("/remote/v1/status", {cache: "no-store"});
		if (!response.ok) throw new Error(`HTTP ${response.status}`);
		render(await response.json());
		setConnection("Connected", "");
	} catch (error) {
		setConnection("Offline", "offline");
	}
}

async function sendCommand(type, action, value, index) {
	if (busy) return;
	busy = true;
	document.querySelectorAll("button").forEach(button => button.disabled = true);
	try {
		const body = {type, action, stateVersion};
		if (value !== undefined) body.value = value;
		if (index !== undefined) body.index = index;
		const response = await fetch("/remote/v1/command", {
			method: "POST",
			headers: {"Content-Type": "application/json"},
			body: JSON.stringify(body),
		});
		const result = await response.json();
		if (!response.ok) {
			await refresh(true);
			throw new Error(result.error || result.message || `HTTP ${response.status}`);
		}
		stateVersion = result.stateVersion || stateVersion;
		await new Promise(resolve => setTimeout(resolve, 30));
		await refresh();
	} catch (error) {
		showError(error.message);
	} finally {
		busy = false;
		document.querySelectorAll("button").forEach(button => button.disabled = false);
	}
}

document.querySelectorAll("[data-command]").forEach(button => {
	button.addEventListener("click", () => sendCommand(button.dataset.command, button.dataset.action));
});

searchElement.addEventListener("input", () => {
	clearTimeout(searchTimer);
	searchTimer = setTimeout(() => sendCommand("search", "", searchElement.value), 250);
});

document.addEventListener("keydown", event => {
	if (event.target === searchElement) return;
	const actions = {
		ArrowUp: "up",
		ArrowDown: "down",
		ArrowLeft: "left",
		ArrowRight: "right",
		Enter: "start",
		Escape: "cancel",
		" ": "pause",
	};
	const action = actions[event.key];
	if (action) {
		event.preventDefault();
		sendCommand("navigate", action);
	}
});

refresh();
setInterval(refresh, 400);
