/*
    Helper functions for songs.
*/
"use strict";

/*
    Builds the metadata string for a song row.
    This function is used in 'search.js' and 'playlist.js' to display consistent song metadata.
    It returns a string containing language, edition, providedBy, comment, and tags.
*/
function buildSongMeta(songObject) {
    var meta = "";
    meta += songObject.Language.length > 0 ? " | " + escapeHtml(songObject.Language) : "";
    meta += songObject.Edition.length > 0 ? " | " + escapeHtml(songObject.Edition) : "";
    meta += songObject.ProvidedBy.length > 0 ? " | " + escapeHtml(songObject.ProvidedBy) : "";
    meta += songObject.Comment.length > 0 ? " | " + escapeHtml(songObject.Comment) : "";
    meta += songObject.Tags.length > 0 ? " | " + escapeHtml(songObject.Tags) : "";
    return meta;
}

/*
    Adds a song to the current playlist.
    This function is used within 'search.js' and 'database.js'.
    After the API call it builds an alert wether it succeeded or failed.
    Upon success the player will be moved to the playlist tab.
*/
function addSong(songObjectToSend) {
    $.ajax({
        url: "api/add",
        type: "POST",
        data: songObjectToSend,
        contentType: "application/json; charset=utf-8",
        success: function(data, textStatus, jqXHR) {
            buildAlertMessage("successfully_added_song_to_the_playlist.", "success");
            $("a[href='#playlist']").tab("show");
        },
        error: function(jqXHR, textStatus, errorThrown) {
            buildAlertMessage("failed_adding_song_to_the_playlist!", "danger");
        }
    });
}