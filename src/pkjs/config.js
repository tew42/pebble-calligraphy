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
  '-      -      aaff55 -      -      ffffaa -      aaaaaa ffffff -',
  'aaffaa -      55ff00 aaff00 -      -      ffff55 -      000000 555555',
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
    /* Each swatch is a pointed-top hexagon in its color (::before) under a
       black edge (::after) centered on its outline, EDGE px wide: half inside,
       half outside. Shared edges overlap exactly, so every line in the map,
       between hexagons or around them, is EDGE px. The edge layer overhangs
       the swatch by REACH px, enough for its outer half; its points are the
       swatch's in px, shifted along the outline's normals. */
    var EDGE = 3;
    var REACH = 3;
    var half = EDGE / 2;
    var slant = half / Math.sqrt(3);
    var tip = 2 * slant;
    function point(x, dx, y, dy) {
      var span = '(100% - ' + 2 * REACH + 'px)';
      return 'calc(' + REACH + 'px + ' + x + ' * ' + span + ' + ' + dx + 'px) ' +
             'calc(' + REACH + 'px + ' + y + ' * ' + span + ' + ' + dy + 'px)';
    }
    function outline(out) {
      return [point(0.5, 0, 0, -out * tip), point(1, out * half, 0.25, -out * slant),
              point(1, out * half, 0.75, out * slant), point(0.5, 0, 1, out * tip),
              point(0, -out * half, 0.75, out * slant), point(0, -out * half, 0.25, -out * slant)];
    }
    var outer = outline(1);
    var inner = outline(-1);
    var hexagon = 'polygon(50% 0, 100% 25%, 100% 75%, 50% 100%, 0 75%, 0 25%)';
    var edge = 'polygon(evenodd, ' + outer.concat(outer[0], inner, inner[0]).join(', ') + ')';
    var scope = '.' + HEX_CLASS + ' .color-box';
    var style = document.createElement('style');
    style.id = HEX_CLASS;
    style.textContent =
      /* The swatch keeps its place and clicks; its color moves to ::before.
         Clay's selection shadow and enlargement would break the edges. */
      scope + '[data-value]{position:relative;background:none !important;' +
        'box-shadow:none !important;transform:none !important}' +
      scope + '[data-value]::before{content:"";position:absolute;top:0;right:0;bottom:0;' +
        'left:0;background-color:var(--swatch);-webkit-clip-path:' + hexagon +
        ';clip-path:' + hexagon + '}' +
      scope + '[data-value]::after{content:"";position:absolute;top:-' + REACH + 'px;right:-' +
        REACH + 'px;bottom:-' + REACH + 'px;left:-' + REACH + 'px;background:#000;' +
        'pointer-events:none;-webkit-clip-path:' + edge + ';clip-path:' + edge + '}' +
      /* The pick: a white dot in a black ring, which shows on every color. */
      scope + '.selected::before{background-image:' +
        'radial-gradient(circle,#fff 0 14%,#000 14% 22%,transparent 22%)}';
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
      box.style.setProperty('--swatch', box.style.backgroundColor);
      box.style.width = width + '%';
      box.style.height = (hexHeight / pickerHeight * 100) + '%';
      box.style.marginBottom = (-hexHeight / 4) + '%';
    }
    var wrap = picker.querySelector('.color-box-wrap');
    if (wrap) {
      wrap.style.paddingBottom = pickerHeight + '%';
    }
  }

  page.on(page.EVENTS.AFTER_BUILD, function () {
    addHexStyle();
    page.getItemsByType('color').forEach(function (item) {
      shapePicker(item.$element[0]);
      /* Clay marks the pick and fills the label's swatch only on a change,
         and black (0) reads as no change from its empty start: show it now. */
      item.trigger('change');
    });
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
