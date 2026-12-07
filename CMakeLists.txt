cmake_minimum_required(VERSION 3.20)

# Before project(): the SDK selects the toolchain.
find_package(PebbleSDK REQUIRED HINTS $ENV{PEBBLE_SDK})

project(calligraphy C)

pebble_app(SOURCES src/c/main.c)

# enableMultiJS: webpack bundles these from src/pkjs/index.js.
pebble_js(SOURCES src/pkjs/index.js src/pkjs/config.js)

# Development only: UP and DOWN step the time by a minute and an hour.
# Watchfaces get no buttons, so this needs "watchface": false in package.json,
# and refuses to build a watchface.
option(CALLIGRAPHY_DEBUG_TIME "Step the time with UP and DOWN (watchapp builds only)" OFF)
if(CALLIGRAPHY_DEBUG_TIME)
  file(READ ${PEBBLE_PROJECT_JSON} project)
  string(JSON watchface ERROR_VARIABLE no_watchface GET "${project}" info watchapp watchface)
  if(watchface)
    message(FATAL_ERROR
      "CALLIGRAPHY_DEBUG_TIME needs a watchapp build: set \"watchface\": false in package.json")
  endif()
  target_compile_definitions(app INTERFACE CALLIGRAPHY_DEBUG_TIME)
endif()
