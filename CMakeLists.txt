cmake_minimum_required(VERSION 3.20)

# Before project(): the SDK selects the toolchain.
find_package(PebbleSDK REQUIRED HINTS $ENV{PEBBLE_SDK})

project(calligraphy C)

pebble_app(SOURCES src/c/main.c)

# enableMultiJS: webpack bundles these from src/pkjs/index.js.
pebble_js(SOURCES src/pkjs/index.js src/pkjs/config.js)
