/*
 * Opens the settings page and sends the result to the watch.  The page is
 * built when it opens, so its ranges and defaults match the watch being
 * configured (see config.js); Clay's automatic handling would build it once.
 *
 * Needs no permissions (package.json declares an empty usesPermissions with
 * manifestVersion 2): the page is generated on the phone with everything
 * inline, and the result goes to the watch by AppMessage.  Clay is the
 * maintained fork, @rebble/clay, which supports gabbro.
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
    return; /* closed without a result the page understands */
  }
  Pebble.sendAppMessage(settings, null, function (error) {
    console.log('Settings not delivered: ' + JSON.stringify(error));
  });
});
