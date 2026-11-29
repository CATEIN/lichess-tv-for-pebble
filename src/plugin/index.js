// Lichess TV's phone-side plugin.
//
// This runs on the phone apart from the watchapp's PebbleKit JS (src/pkjs):
// it is copied into the .pbw as this single file (no webpack, so no
// require), keeps no state between requests, and shares only localStorage
// with the app. Watchfaces, dashboard tiles and the phone's agent read its
// sources with Pebble.subscribeToSource and call its action with
// Pebble.invokeAction; package.json ("pebble.plugin") declares both.
//
// Sources (category "lichess"):
//   tv          the game on the channel the watchapp is set to
//   channels    every Lichess TV channel and who's featured on it
//   streamers   Lichess streamers live right now
//   broadcasts  top official broadcasts that are running
// Action:
//   set_channel which TV channel the watchapp opens on

var API = 'https://lichess.org';

// Same key and values as STORAGE_KEY_CHANNEL / CHANNEL_LABELS in
// src/pkjs/index.js, where '' is the Top Rated feed. Lichess's
// /api/tv/channels calls that one "best".
var STORAGE_KEY_CHANNEL = 'lichess_tv_channel';
var CHANNELS = [
  ['best', 'Top Rated'],
  ['bullet', 'Bullet'],
  ['blitz', 'Blitz'],
  ['rapid', 'Rapid'],
  ['classical', 'Classical'],
  ['chess960', 'Chess960'],
  ['crazyhouse', 'Crazyhouse'],
  ['antichess', 'Antichess'],
  ['atomic', 'Atomic'],
  ['horde', 'Horde'],
  ['racingKings', 'Racing Kings'],
  ['threeCheck', 'Three-check'],
  ['ultraBullet', 'UltraBullet'],
  ['bot', 'Bot'],
  ['computer', 'Computer']
];

function channelLabel(key) {
  for (var i = 0; i < CHANNELS.length; i++) {
    if (CHANNELS[i][0] === key) return CHANNELS[i][1];
  }
  return key;
}

function savedChannel() {
  var saved = null;
  try { saved = localStorage.getItem(STORAGE_KEY_CHANNEL); } catch (e) {}
  return saved ? saved : 'best';
}

function getJson(path) {
  return fetch(API + path, { headers: { Accept: 'application/json' } }).then(function (res) {
    if (!res.ok) throw new Error('lichess.org answered ' + res.status + ' for ' + path);
    return res.json();
  });
}

function text(s) { return { shortText: { text: String(s) } }; }
function longText(s) { return { longText: { text: String(s) } }; }
function number(n, unit) {
  var v = { value: n };
  if (unit) v.unit = unit;
  return { numericValue: v, shortText: { text: String(n) } };
}

// "GM Hikaru" - a TV/game player object is {user: {name, title}, rating}.
function playerName(p) {
  if (!p) return '?';
  var user = p.user || {};
  var name = user.name || (p.aiLevel ? 'Stockfish level ' + p.aiLevel : 'Anonymous');
  return (user.title ? user.title + ' ' : '') + name;
}

function playerLine(p) {
  return playerName(p) + (p && p.rating ? ' (' + p.rating + ')' : '');
}

var HOW = {
  mate: 'checkmate', resign: 'resignation', outoftime: 'time', timeout: 'timeout',
  stalemate: 'stalemate', draw: 'agreement', cheat: 'cheat detection',
  variantEnd: 'variant rules', noStart: 'no start'
};

function gameStatus(game, fen) {
  if (game.status === 'started' || game.status === 'created') {
    return ((fen || '').split(' ')[1] === 'b' ? 'Black' : 'White') + ' to move';
  }
  if (game.status === 'aborted') return 'Aborted';
  var how = HOW[game.status] || game.status;
  if (game.winner) {
    return (game.winner === 'white' ? 'White' : 'Black') + ' won by ' + how;
  }
  return 'Draw by ' + how;
}

function tvInstance(channel) {
  return getJson('/api/tv/channels').then(function (channels) {
    var featured = channels[channel] || channels.best;
    if (!featured || !featured.gameId) throw new Error('No game on ' + channelLabel(channel));
    return getJson('/game/export/' + featured.gameId +
      '?moves=true&clocks=false&evals=false&opening=true&lastFen=true');
  }).then(function (game) {
    var players = game.players || {};
    var moves = game.moves ? game.moves.split(' ') : [];
    var status = gameStatus(game, game.lastFen);
    var props = {
      name: text('Lichess TV: ' + channelLabel(channel)),
      channel: text(channelLabel(channel)),
      players: text(playerName(players.white) + ' vs ' + playerName(players.black)),
      white: text(playerLine(players.white)),
      black: text(playerLine(players.black)),
      status: text(status),
      live: { boolean: { value: game.status === 'started' } },
      moves: number(moves.length, 'ply'),
      speed: text(game.speed || game.perf || ''),
      url: longText(API + '/' + game.id)
    };
    if (moves.length) {
      var n = Math.ceil(moves.length / 2);
      props.last_move = text(n + (moves.length % 2 ? '. ' : '... ') + moves[moves.length - 1]);
    }
    if (players.white && players.white.rating) props.white_rating = number(players.white.rating);
    if (players.black && players.black.rating) props.black_rating = number(players.black.rating);
    if (game.lastFen) props.fen = longText(game.lastFen);
    if (game.opening && game.opening.name) props.opening = longText(game.opening.name);
    if (game.createdAt) props.started = { timestamp: { value: Math.floor(game.createdAt / 1000) } };
    return [{ instanceId: channel, properties: props }];
  });
}

function channelInstances() {
  return getJson('/api/tv/channels').then(function (channels) {
    var out = [];
    CHANNELS.forEach(function (c) {
      var featured = channels[c[0]];
      if (!featured) return;
      out.push({
        instanceId: c[0],
        properties: {
          name: text(c[1]),
          player: text(playerName(featured) + (featured.rating ? ' (' + featured.rating + ')' : '')),
          url: longText(API + '/' + featured.gameId)
        }
      });
    });
    return out;
  });
}

function streamerInstances() {
  return getJson('/api/streamer/live').then(function (streamers) {
    return (streamers || []).map(function (s) {
      var stream = s.stream || {};
      var props = {
        name: text((s.title ? s.title + ' ' : '') + s.name),
        live: { boolean: { value: true } },
        url: longText(API + '/streamer/' + s.id)
      };
      if (stream.status) props.stream_title = longText(stream.status);
      if (stream.service) props.service = text(stream.service);
      return { instanceId: s.id, properties: props };
    });
  });
}

function broadcastInstances() {
  return getJson('/api/broadcast/top?page=1').then(function (top) {
    return (top.active || []).map(function (b) {
      var tour = b.tour || {};
      var round = b.round || {};
      var props = {
        name: text(tour.name || 'Broadcast'),
        live: { boolean: { value: !!round.ongoing } },
        url: longText(round.url || tour.url || API + '/broadcast')
      };
      if (round.name) props.round = text(round.name);
      if (round.startsAt) props.starts = { timestamp: { value: Math.floor(round.startsAt / 1000) } };
      if (tour.info && tour.info.players) props.players = longText(tour.info.players);
      return { instanceId: round.id || tour.id, properties: props };
    });
  });
}

var SOURCES = {
  tv: { load: function () { return tvInstance(savedChannel()); }, ttlSec: 30 },
  channels: { load: channelInstances, ttlSec: 120 },
  streamers: { load: streamerInstances, ttlSec: 120 },
  broadcasts: { load: broadcastInstances, ttlSec: 600 }
};

Pebble.registerSourceHandler(function (request, respond) {
  var source = request.category === 'lichess' && SOURCES[request.item];
  if (!source) {
    respond.error('INVALID_REQUEST', 'Lichess TV has no source ' + request.category + '/' + request.item);
    return;
  }
  return source.load().then(function (instances) {
    if (request.limit) instances = instances.slice(0, request.limit);
    respond.data({ validUntilMs: Date.now() + source.ttlSec * 1000, instances: instances });
  }).catch(function (e) {
    console.log('lichess-tv plugin: ' + request.item + ' failed: ' + (e && e.message));
    respond.error('UNKNOWN', (e && e.message) || 'lichess.org request failed');
  });
});

Pebble.registerActionHandler(function (request, respond) {
  if (request.action !== 'set_channel') {
    respond.error('INVALID_REQUEST', 'Unknown action ' + request.action);
    return;
  }
  var channel = request.args && request.args.channel;
  var known = CHANNELS.some(function (c) { return c[0] === channel; });
  if (!known) {
    respond.error('INVALID_ARGS', 'channel must be one of: ' +
      CHANNELS.map(function (c) { return c[0]; }).join(', '));
    return;
  }
  localStorage.setItem(STORAGE_KEY_CHANNEL, channel === 'best' ? '' : channel);
  respond.ok({
    text: 'Lichess TV will open on ' + channelLabel(channel) + '.',
    refreshed: ['lichess/tv']
  });
});
