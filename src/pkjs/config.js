/*
 * The settings page, built for the watch it configures: the widths have their
 * own pixel ranges and defaults per watch, matching the limits in
 * src/c/main.c.  Every value reaches the watch as an integer; Clay sends the
 * half-pixel tip slider in tenths of a pixel and a color as 0xRRGGBB.
 */
var WATCHES = {
  emery: { width: { min: 5, max: 15, def: 6 }, tipMax: 5 },
  gabbro: { width: { min: 6, max: 20, def: 8 }, tipMax: 6 }
};

/* All 64 colors as interlocking hexagons, like the SDK's color map. Each row
   lists ten hexagon positions ('-' for none); odd rows sit half a hexagon to
   the left. Clay lays the picker out on a grid of half-hexagon cells, so each
   row becomes twenty cells, and pageScript draws the hexagons over them. */
var HEX_ROWS = [
  '-      -      aaff55 -      -      ffffaa ffffff aaaaaa -      -',
  'aaffaa -      55ff00 aaff00 -      -      ffff55 -      555555 000000',
  '55ff55 00ff00 -      -      -      ffff00 ffaa55 -      -      -',
  '-      00ff55 00aa00 55aa00 aaaa55 aaaa00 ffaa00 ff5500 -      ffaaaa',
  '55ffaa 00aa55 55aa55 005500 555500 -      aa5500 ff0000 ff5555 -',
  '-      00ffaa 00aaaa 55aaaa 005555 -      -      aa5555 ff0055 -',
  '55ffff 00ffff -      0055aa -      -      550000 aa0000 -      -',
  'aaffff -      -      00aaff 0000aa 000055 550055 aa0055 ff00aa -',
  '-      -      55aaff 0000ff 5500ff 5500aa aa00aa ff00ff ff55aa -',
  '-      -      -      0055ff 5555ff 5555aa aa00ff aa55aa ff55ff ffaaff',
  '-      -      -      -      aaaaff -      aa55ff -      -      -'
];

function hexLayout() {
  return HEX_ROWS.map(function (row, index) {
    var cells = [];
    row.split(/ +/).forEach(function (color) {
      var hexagon = color === '-' ? false : color;
      if (index % 2 === 0) {
        cells.push(false, hexagon);
      } else {
        cells.push(hexagon, false);
      }
    });
    return cells;
  });
}

function watchFor(platform) {
  return WATCHES[platform] || WATCHES.emery;
}

function build(platform) {
  var watch = watchFor(platform);
  return [
    { type: 'heading', defaultValue: 'Calligraphy' },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Minute hand' },
        {
          type: 'slider',
          messageKey: 'MinuteLength',
          label: 'Length (%)',
          description: 'Percent of the face radius.',
          defaultValue: 90,
          min: 80,
          max: 95,
          step: 1
        },
        {
          type: 'slider',
          messageKey: 'MinuteTip',
          label: 'Tip width (px)',
          description: 'Width at the tip. At 1 px the hand ends in a fine point.',
          defaultValue: 1,
          min: 1,
          max: watch.tipMax,
          step: 0.5
        }
      ]
    },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Hour hand' },
        {
          type: 'slider',
          messageKey: 'HourLength',
          label: 'Length (%)',
          description: 'Percent of the minute hand\'s length.',
          defaultValue: 67,
          min: 60,
          max: 80,
          step: 1
        },
        {
          type: 'slider',
          messageKey: 'StrokeWeight',
          label: 'Width (px)',
          description: 'Width of the hour hand. The stroke tapers from here to the minute hand\'s tip.',
          defaultValue: watch.width.def,
          min: watch.width.min,
          max: watch.width.max,
          step: 1
        }
      ]
    },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Colors' },
        {
          type: 'color',
          messageKey: 'StrokeColor',
          label: 'Stroke',
          description: 'Color of the hands.',
          defaultValue: 'ffffff',
          sunlight: false,
          layout: hexLayout()
        },
        {
          type: 'color',
          messageKey: 'BackgroundColor',
          label: 'Background',
          description: 'Color of the face.',
          defaultValue: '000000',
          sunlight: false,
          layout: hexLayout()
        },
        {
          type: 'text',
          defaultValue: 'Colors too close to the other one are dimmed: the watch ' +
                        'has no shade between them to smooth the edges with.'
        }
      ]
    },
    {
      type: 'button',
      id: 'Reset',
      defaultValue: 'Reset to defaults',
      description: 'Sets every setting back to its default. Save to apply.'
    },
    { type: 'submit', defaultValue: 'Save' }
  ];
}

/* Runs inside the settings page, so Clay passes it as source text: it can use
   nothing from this file.  Draws the color pickers as hexagons and wires the
   reset button to put every setting back to its default.

   The hexagons reshape Clay's square swatches through its DOM (.color-box,
   .color-box-wrap), which is internal to Clay: a version that renames those
   leaves plain squares, still in the same places and still working. */
function pageScript() {
  var page = this;
  var HEX_CLASS = 'hex-map';

  function addHexStyle() {
    if (document.getElementById(HEX_CLASS)) {
      return;
    }
    /* A pointed-top hexagon, and a thin black ring inside its edge. */
    var hexagon = 'polygon(50% 0, 100% 25%, 100% 75%, 50% 100%, 0 75%, 0 25%)';
    var ring = 'polygon(evenodd, 50% 0, 100% 25%, 100% 75%, 50% 100%, 0 75%, 0 25%, 50% 0, ' +
               '50% 4%, 4% 27%, 4% 73%, 50% 96%, 96% 73%, 96% 27%, 50% 4%)';
    var scope = '.' + HEX_CLASS + ' .color-box';
    var style = document.createElement('style');
    style.id = HEX_CLASS;
    style.textContent =
      scope + '[data-value]{position:relative;-webkit-clip-path:' + hexagon +
        ';clip-path:' + hexagon + '}' +
      scope + '[data-value]::after{content:"";position:absolute;top:0;right:0;bottom:0;' +
        'left:0;background:#000;-webkit-clip-path:' + ring + ';clip-path:' + ring + '}' +
      /* The clip hides Clay's selection shadow: mark the pick with a dot. */
      scope + '.selected{box-shadow:none;background-image:' +
        'radial-gradient(circle,#fff 0 14%,#000 14% 22%,transparent 22%) !important}' +
      scope + '.too-close{opacity:.2;pointer-events:none}';
    document.head.appendChild(style);
  }

  /* Each hexagon spans two of Clay's cells; rows sit 3/4 of a hexagon apart.
     Heights in % are of the picker's height, margins of its width. */
  function shapePicker(picker) {
    var cells = picker.querySelectorAll('.color-box');
    if (!cells.length) {
      return;
    }
    var width = 2 * parseFloat(cells[0].style.width);
    var columns = Math.round(200 / width);
    var rows = Math.round(cells.length / columns);
    var hexHeight = width * 2 / Math.sqrt(3);
    var pickerHeight = rows * hexHeight * 3 / 4 + hexHeight / 4;
    picker.classList.add(HEX_CLASS);
    for (var index = 0; index < cells.length; index++) {
      var box = cells[index];
      if (!box.getAttribute('data-value')) {
        box.style.height = (hexHeight * 3 / 4 / pickerHeight * 100) + '%';
        continue;
      }
      var gap = box.nextElementSibling;
      if (gap && !gap.getAttribute('data-value')) {
        gap.style.display = 'none';
      }
      box.style.width = width + '%';
      box.style.height = (hexHeight / pickerHeight * 100) + '%';
      box.style.marginBottom = (-hexHeight / 4) + '%';
    }
    var wrap = picker.querySelector('.color-box-wrap');
    if (wrap) {
      wrap.style.paddingBottom = pickerHeight + '%';
    }
  }

  /* The watch antialiases by blending each channel a third and two thirds of
     the way, rounded to its four levels: two colors with every channel at most
     one level apart have no shade between them, and their edges go hard. */
  function tooClose(first, second) {
    for (var shift = 0; shift < 24; shift += 8) {
      var levels = Math.abs(((first >> shift) & 0xff) - ((second >> shift) & 0xff));
      if (levels >= 0xaa) {
        return false;
      }
    }
    return true;
  }

  /* Dims the colors in one picker that are too close to the other's pick. */
  function guard(picker, other) {
    var boxes = picker.$element[0].querySelectorAll('.color-box[data-value]');
    for (var index = 0; index < boxes.length; index++) {
      var color = parseInt(boxes[index].getAttribute('data-value'), 10);
      boxes[index].classList.toggle('too-close', tooClose(color, other.get()));
    }
  }

  page.on(page.EVENTS.AFTER_BUILD, function () {
    addHexStyle();
    page.getItemsByType('color').forEach(function (item) {
      shapePicker(item.$element[0]);
    });
    var stroke = page.getItemByMessageKey('StrokeColor');
    var background = page.getItemByMessageKey('BackgroundColor');
    stroke.on('change', function () { guard(background, stroke); });
    background.on('change', function () { guard(stroke, background); });
    guard(background, stroke);
    guard(stroke, background);
    page.getItemById('Reset').on('click', function () {
      page.getAllItems().forEach(function (item) {
        if (item.messageKey) {
          item.set(item.config.defaultValue);
        }
      });
    });
  });
}

function clamp(value, min, max) {
  return Math.min(max, Math.max(min, value));
}

/* Clay keeps one saved set per phone, shared by every watch; a width saved on
   one watch can be out of range on another.  Pulls the saved widths into the
   range of the watch being configured. */
function savedInRange(saved, platform) {
  var watch = watchFor(platform);
  var inRange = {};
  if (saved.StrokeWeight !== undefined) {
    inRange.StrokeWeight = clamp(Number(saved.StrokeWeight) || watch.width.def,
                                 watch.width.min, watch.width.max);
  }
  if (saved.MinuteTip !== undefined) {
    inRange.MinuteTip = clamp(Number(saved.MinuteTip) || 1, 1, watch.tipMax);
  }
  return inRange;
}

module.exports = { build: build, pageScript: pageScript, savedInRange: savedInRange };
