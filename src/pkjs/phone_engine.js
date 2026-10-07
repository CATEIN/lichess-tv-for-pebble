// Stockfish running on the phone itself, for the eval bar (see the
// "Evaluation bar" section of index.js).
//
// The engine is stockfish.js's lite single-threaded WebAssembly build,
// bundled into the app by tools/build-stockfish.py as text + base64 (the
// phone-side bundle can only hold .js/.json). Both halves become Blob URLs
// and the engine runs in a Web Worker - its worker script reads the .wasm
// URL from its own location's #fragment - so searches never block the
// AppMessage/stream handling on the main thread.
//
// Needs WebAssembly + Worker + Blob URLs, which the Pebble app's Android
// WebView has; isSupported() reports false anywhere else, and
// evaluate() calls back with null whenever the engine can't answer, so
// the caller can fall back to a hosted engine.

var ENGINE = require('./stockfish_engine');

// Stops at whichever comes first.
var SEARCH_COMMAND = 'go depth 16 movetime 1200';
// Top lines reported back (shown beside the board in the everything view).
var MULTI_PV = 3;
var STARTUP_TIMEOUT_MS = 15000;
var SEARCH_TIMEOUT_MS = 6000;

var s_worker = null;
var s_ready = false;
var s_failed = false;
var s_waiting = null;   // a request made before the engine finished starting
var s_search = null;    // { sideToMove, callback, lines, timer } while searching
var s_startedAt = 0;

function isSupported() {
  return typeof WebAssembly === 'object' && typeof Worker === 'function' &&
    typeof Blob === 'function' && typeof URL !== 'undefined' &&
    typeof URL.createObjectURL === 'function' && typeof atob === 'function';
}

function available() {
  return !s_failed && isSupported();
}

function base64ToBytes(b64) {
  var bin = atob(b64);
  var bytes = new Uint8Array(bin.length);
  for (var i = 0; i < bin.length; i++) bytes[i] = bin.charCodeAt(i);
  return bytes;
}

function fail(reason) {
  console.log('lichess-tv: phone engine unavailable: ' + reason);
  s_failed = true;
  s_ready = false;
  if (s_worker) {
    try { s_worker.terminate(); } catch (e) {}
    s_worker = null;
  }
  if (s_waiting) { var w = s_waiting; s_waiting = null; w.callback(null); }
  finishSearch(null);
}

function finishSearch(result) {
  if (!s_search) return;
  var search = s_search;
  s_search = null;
  clearTimeout(search.timer);
  search.callback(result);
}

// The finished search: lines[0] is the best line. Scores are from the side
// to move's point of view in UCI; flip Black's so the result is always
// White's view, like every other eval source.
function searchResult(search) {
  var lines = [];
  for (var i = 1; i <= MULTI_PV; i++) {
    var l = search.lines[i];
    if (!l || !l.uci) continue;
    var cp = (l.cp === null) ? null : (search.sideToMove === 'b' ? -l.cp : l.cp);
    var mate = (l.mate === null) ? null : (search.sideToMove === 'b' ? -l.mate : l.mate);
    lines.push({ uci: l.uci, cp: cp, mate: mate });
  }
  if (!lines.length) return null;
  return { cp: lines[0].cp, mate: lines[0].mate, depth: search.lines[1] ? search.lines[1].depth : 0, lines: lines };
}

function onLine(line) {
  if (line === 'readyok' && !s_ready) {
    s_ready = true;
    console.log('lichess-tv: phone engine ready (Stockfish ' + ENGINE.version + ' lite) in ' +
      (Date.now() - s_startedAt) + 'ms');
    if (s_waiting) {
      var w = s_waiting;
      s_waiting = null;
      startSearch(w.fen, w.sideToMove, w.callback);
    }
    return;
  }
  if (!s_search) return;
  if (line.indexOf('info ') === 0 && line.indexOf(' pv ') !== -1 &&
      line.indexOf('lowerbound') === -1 && line.indexOf('upperbound') === -1) {
    var score = line.match(/ score (cp|mate) (-?\d+)/);
    var pv = line.match(/ pv (\S+)/);
    if (score && pv) {
      var multipv = line.match(/ multipv (\d+)/);
      var depth = line.match(/ depth (\d+)/);
      var value = parseInt(score[2], 10);
      s_search.lines[multipv ? parseInt(multipv[1], 10) : 1] = {
        uci: pv[1],
        cp: (score[1] === 'cp') ? value : null,
        mate: (score[1] === 'mate') ? value : null,
        depth: depth ? parseInt(depth[1], 10) : 0
      };
    }
    return;
  }
  if (line.indexOf('bestmove') === 0) {
    finishSearch(searchResult(s_search));
  }
}

function start() {
  if (s_worker || s_failed) return;
  if (!isSupported()) { fail('no WebAssembly/Worker support'); return; }
  s_startedAt = Date.now();
  try {
    var wasmUrl = URL.createObjectURL(new Blob([base64ToBytes(ENGINE.wasmBase64)], { type: 'application/wasm' }));
    var scriptUrl = URL.createObjectURL(new Blob([ENGINE.script], { type: 'application/javascript' }));
    s_worker = new Worker(scriptUrl + '#' + encodeURIComponent(wasmUrl));
    s_worker.onmessage = function (e) { onLine(String(e.data)); };
    s_worker.onerror = function (e) { fail('worker error ' + (e && e.message)); };
    s_worker.postMessage('uci');
    s_worker.postMessage('setoption name MultiPV value ' + MULTI_PV);
    s_worker.postMessage('isready');
    var worker = s_worker;
    setTimeout(function () {
      // Only if this same worker is still starting - not one that was shut
      // down (and maybe replaced) in the meantime.
      if (s_worker === worker && !s_ready && !s_failed) fail('startup timed out');
    }, STARTUP_TIMEOUT_MS);
  } catch (e) {
    fail('start failed: ' + e);
  }
}

function startSearch(fen, sideToMove, callback) {
  s_search = {
    sideToMove: sideToMove,
    callback: callback,
    lines: {},
    timer: setTimeout(function () { stop(); }, SEARCH_TIMEOUT_MS)
  };
  s_worker.postMessage('position fen ' + fen);
  s_worker.postMessage(SEARCH_COMMAND);
}

// Calls back once with { cp, mate, depth, lines: [{ uci, cp, mate }] } -
// the best line's score plus up to MULTI_PV lines, best first, all from
// White's point of view - or null.
// Only one search at a time - the caller (index.js) already queues.
function evaluate(fen, sideToMove, callback) {
  if (!available()) { callback(null); return; }
  if (s_search) { callback(null); return; }
  start();
  if (s_failed) { callback(null); return; }
  if (!s_ready) {
    if (s_waiting) s_waiting.callback(null);
    s_waiting = { fen: fen, sideToMove: sideToMove, callback: callback };
    return;
  }
  startSearch(fen, sideToMove, callback);
}

// Cuts the current search short (it still calls back, with the best score
// found so far) - used when a newer position is waiting.
function stop() {
  if (s_search && s_worker) s_worker.postMessage('stop');
}

// Stops the engine and frees it (a later evaluate()/prewarm() starts it
// again) - for when nothing needs evals any more.
function shutdown() {
  if (!s_worker) return;
  var search = s_search;
  var waiting = s_waiting;
  s_search = null;
  s_waiting = null;
  if (search) clearTimeout(search.timer);
  try { s_worker.terminate(); } catch (e) {}
  s_worker = null;
  s_ready = false;
  console.log('lichess-tv: phone engine stopped (not needed)');
  if (search) search.callback(null);
  if (waiting) waiting.callback(null);
}

// Starts loading the engine ahead of the first position that needs it.
function prewarm() {
  if (available()) start();
}

module.exports = {
  isSupported: isSupported,
  available: available,
  evaluate: evaluate,
  stop: stop,
  prewarm: prewarm,
  shutdown: shutdown
};
