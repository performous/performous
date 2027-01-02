// Deliberately old JavaScript (ES5), so that it runs in browsers too old for the main script (mic.js): it reports
// errors, including the main script failing to parse, to the server, and says on the page what went wrong.
(function () {
  function post(obj) {
    try {
      var x = new XMLHttpRequest();
      x.open('POST', '/report', true);
      x.setRequestHeader('Content-Type', 'application/json');
      x.send(JSON.stringify(obj));
    } catch (e) {}
  }
  window.webmikePost = post;
  window.onerror = function (msg, file, line) {
    post({ t: 'error', msg: msg + ' (' + file + ':' + line + ')' });
  };
  // Once the page has loaded, so all of its scripts have run or failed
  window.onload = function () {
    if (window.webmikeStarted) return;
    document.getElementById('early').textContent =
      'This browser could not run the page\'s script: it is probably too old, or the script did not load. ' + navigator.userAgent;
    post({ t: 'error', msg: 'the main script did not run (too old a browser?): ' + navigator.userAgent });
  };
})();
