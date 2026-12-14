/*
 * The settings page, built per watch; ranges and defaults must match
 * src/c/main.c.  Values reach the watch as integers: the 0.5 px tip slider in
 * tenths, colors as 0xRRGGBB.
 */
var WATCHES = {
  emery: { width: { min: 5, max: 15, def: 6 }, tipMax: 5 },
  gabbro: { width: { min: 6, max: 20, def: 8 }, tipMax: 6 }
};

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
          sunlight: false
        },
        {
          type: 'color',
          messageKey: 'BackgroundColor',
          label: 'Background',
          description: 'Color of the face.',
          defaultValue: '000000',
          sunlight: false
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

/* Runs in the settings page (Clay passes it as source text), so it can use
   nothing from this file.  Wires the reset button to restore the defaults. */
function pageScript() {
  var page = this;

  page.on(page.EVENTS.AFTER_BUILD, function () {
    page.getItemsByType('color').forEach(function (item) {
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

/* Clay keeps one saved set per phone, shared by every watch, so pull the
   saved widths into the range of the watch being configured. */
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
