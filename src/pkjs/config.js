/*
 * The settings page, built for the watch it configures: stroke weight and
 * minute tip have their own pixel ranges and defaults per watch, matching the
 * limits in src/c/main.c.  The minute tip is sent in half pixels (a list value
 * of "2" is 1 px).
 */
var WATCHES = {
  emery: { weight: { min: 5, max: 15, def: 6 }, tipMaxHalfPx: 10 },
  gabbro: { weight: { min: 6, max: 20, def: 8 }, tipMaxHalfPx: 12 }
};

function tipOptions(maxHalfPx) {
  var options = [];
  for (var half = 2; half <= maxHalfPx; half++) {
    options.push({ label: (half / 2) + ' px', value: String(half) });
  }
  return options;
}

module.exports = function buildConfig(platform) {
  var watch = WATCHES[platform] || WATCHES.emery;
  return [
    { type: 'heading', defaultValue: 'Calligraphy' },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Stroke' },
        {
          type: 'slider',
          messageKey: 'StrokeWeight',
          label: 'Stroke weight (px)',
          defaultValue: watch.weight.def,
          min: watch.weight.min,
          max: watch.weight.max,
          step: 1
        },
        {
          type: 'select',
          messageKey: 'MinuteTip',
          label: 'Minute tip',
          defaultValue: '2',
          options: tipOptions(watch.tipMaxHalfPx)
        }
      ]
    },
    {
      type: 'section',
      items: [
        { type: 'heading', defaultValue: 'Hands' },
        {
          type: 'slider',
          messageKey: 'MinuteLength',
          label: 'Minute hand (% of face radius)',
          defaultValue: 90,
          min: 80,
          max: 95,
          step: 1
        },
        {
          type: 'slider',
          messageKey: 'HourLength',
          label: 'Hour hand (% of minute hand)',
          defaultValue: 67,
          min: 60,
          max: 80,
          step: 1
        }
      ]
    },
    { type: 'submit', defaultValue: 'Save' }
  ];
};
