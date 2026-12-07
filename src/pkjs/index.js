/*
 * Opens the settings page and sends the result to the watch.  The page is
 * built when it opens, so its ranges and defaults match the watch being
 * configured (see config.js); Clay's automatic handling would build it once.
 *
 * Needs no permissions (package.json declares an empty usesPermissions): the
 * page is generated on the phone with everything inline, and the result goes
 * to the watch by AppMessage.  Clay is the maintained fork, @rebble/clay,
 * which supports gabbro; the original pebble-clay stops at emery.
 */
var Clay = require('@rebble/clay');
var buildConfig = require('./config');

var clay = null;

function activePlatform() {
  var info = Pebble.getActiveWatchInfo && Pebble.getActiveWatchInfo();
  return (info && info.platform) || 'emery';
}

Pebble.addEventListener('showConfiguration', function () {
  clay = new Clay(buildConfig(activePlatform()), null, {
    autoHandleEvents: false
  });
  Pebble.openURL(clay.generateUrl());
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!clay || !e || !e.response) {
    return;
  }
  Pebble.sendAppMessage(clay.getSettings(e.response), function () {}, function (error) {
    console.log('Settings not delivered: ' + JSON.stringify(error));
  });
});
