/*
 * The settings page is built on every open, with the active watch's ranges
 * (see config.js); Clay's autoHandleEvents would build it once.  No
 * permissions needed (package.json): the page is generated inline on the
 * phone and the result goes to the watch by AppMessage.
 */
var Clay = require('@rebble/clay');
var hexColors = require('pebble-clay-color');
var config = require('./config');

var clay = null;

function activePlatform() {
  var info = Pebble.getActiveWatchInfo && Pebble.getActiveWatchInfo();
  return (info && info.platform) || 'emery';
}

function savedSettings() {
  try {
    return JSON.parse(localStorage.getItem('clay-settings')) || {};
  } catch (error) {
    return {};
  }
}

Pebble.addEventListener('showConfiguration', function () {
  var platform = activePlatform();
  clay = new Clay(config.build(platform), config.pageScript,
                  { autoHandleEvents: false });
  hexColors(clay);
  clay.setSettings(config.savedInRange(savedSettings(), platform));
  Pebble.openURL(clay.generateUrl());
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!clay || !e || !e.response) {
    return;
  }
  var settings;
  try {
    settings = clay.getSettings(e.response);
  } catch (error) {
    return; /* not a response Clay can parse */
  }
  Pebble.sendAppMessage(settings, null, function (error) {
    console.log('Settings not delivered: ' + JSON.stringify(error));
  });
});
