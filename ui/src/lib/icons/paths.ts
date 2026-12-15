export type IconName =
  | 'mic'
  | 'headphones'
  | 'speaker'
  | 'app'
  | 'mute'
  | 'solo'
  | 'settings'
  | 'preset'
  | 'plug'
  | 'warning'
  | 'check'
  | 'close'
  | 'drag-handle'
  | 'tray'
  | 'bluetooth'
  | 'monitor'
  | 'usb'
  | 'radio'
  | 'zap'
  | 'power'
  | 'plus'
  | 'trash'
  | 'link'
  | 'unlink'
  | 'keyboard'
  | 'shield'
  | 'sparkles'
  | 'volume-x'
  | 'volume-2'
  | 'sliders'
  | 'activity'
  | 'refresh'
  | 'x'
  | 'layers'
  | 'copy'
  | 'check-circle'
  | 'alert-triangle'
  | 'arrow-up-right'
  | 'moon'
  | 'sun'
  | 'maximize'
  | 'minimize'
  | 'chevron-down'
  | 'audio-split';

export interface IconShape {
  paths: readonly string[];
  rects?: readonly { x: number; y: number; width: number; height: number; rx?: number }[];
  circles?: readonly { cx: number; cy: number; r: number }[];
}

// Single consistent 24x24px stroke icon set (1.6px stroke, round caps/joins, currentColor, no fills).
export const ICONS: Record<IconName, IconShape> = {
  mic: {
    rects: [{ x: 9, y: 2.5, width: 6, height: 11, rx: 3 }],
    paths: ['M5.5 10.5a6.5 6.5 0 0 0 13 0', 'M12 17v4', 'M8.5 21h7'],
  },
  headphones: {
    rects: [
      { x: 3.5, y: 12.5, width: 3.5, height: 6.5, rx: 1.5 },
      { x: 17, y: 12.5, width: 3.5, height: 6.5, rx: 1.5 },
    ],
    paths: ['M4.5 13v-1.5a7.5 7.5 0 0 1 15 0V13'],
  },
  speaker: {
    paths: [
      'M11 5L6.5 8.5H3.5v7h3L11 19V5z',
      'M15.2 9.2a4 4 0 0 1 0 5.6',
      'M18.2 6.8a7.4 7.4 0 0 1 0 10.4',
    ],
  },
  app: {
    rects: [{ x: 3.5, y: 4.5, width: 17, height: 15, rx: 2 }],
    paths: ['M3.5 9h17', 'M7 6.8h0.5', 'M10 6.8h0.5'],
  },
  mute: {
    paths: [
      'M11 5L6.5 8.5H3.5v7h3L11 19V5z',
      'M15.5 9.5l5 5',
      'M20.5 9.5l-5 5',
    ],
  },
  solo: {
    circles: [
      { cx: 12, cy: 12, r: 7.5 },
      { cx: 12, cy: 12, r: 2.2 },
    ],
    paths: ['M12 2.5v2', 'M12 19.5v2', 'M2.5 12h2', 'M19.5 12h2'],
  },
  settings: {
    circles: [{ cx: 12, cy: 12, r: 2.8 }],
    paths: [
      'M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09a1.65 1.65 0 0 0-1-1.51 1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09a1.65 1.65 0 0 0 1.51-1 1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9c.26.6.78 1 1.51 1H21a2 2 0 1 1 0 4h-.09c-.73 0-1.25.4-1.51 1z',
    ],
  },
  preset: {
    paths: [
      'M4 7h3',
      'M11 7h9',
      'M9 5v4',
      'M4 12h9',
      'M17 12h3',
      'M15 10v4',
      'M4 17h4',
      'M12 17h8',
      'M10 15v4',
    ],
  },
  plug: {
    paths: [
      'M9.5 3.5v4',
      'M14.5 3.5v4',
      'M7 7.5h10v3.5a5 5 0 0 1-10 0V7.5z',
      'M12 16v4.5',
    ],
  },
  warning: {
    paths: [
      'M10.4 4.4L3.3 17a1.8 1.8 0 0 0 1.6 2.7h14.2a1.8 1.8 0 0 0 1.6-2.7L13.6 4.4a1.8 1.8 0 0 0-3.2 0z',
      'M12 9.5v4',
      'M12 16.5v0.2',
    ],
  },
  check: {
    paths: ['M5.5 12.5l4.2 4.2L18.5 7.5'],
  },
  close: {
    paths: ['M6.5 6.5l11 11', 'M17.5 6.5l-11 11'],
  },
  'drag-handle': {
    circles: [
      { cx: 9, cy: 6.5, r: 0.9 },
      { cx: 15, cy: 6.5, r: 0.9 },
      { cx: 9, cy: 12, r: 0.9 },
      { cx: 15, cy: 12, r: 0.9 },
      { cx: 9, cy: 17.5, r: 0.9 },
      { cx: 15, cy: 17.5, r: 0.9 },
    ],
    paths: [],
  },
  tray: {
    paths: [
      'M4 13.5v4a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-4',
      'M4 14h4.5l1.5 2h4l1.5-2H20',
      'M12 4.5v6.5',
      'M9 8l3 3 3-3',
    ],
  },
  bluetooth: {
    paths: ['M7 7.5l10 9-5 4.5V3l5 4.5-10 9'],
  },
  monitor: {
    rects: [{ x: 3, y: 4, width: 18, height: 12, rx: 2 }],
    paths: ['M8.5 20h7', 'M12 16v4'],
  },
  usb: {
    circles: [
      { cx: 12, cy: 19, r: 1.8 },
      { cx: 6.5, cy: 11.5, r: 1.5 },
    ],
    rects: [{ x: 16, y: 9.5, width: 3, height: 3, rx: 0.6 }],
    paths: ['M12 17.2V5', 'M9.5 7.5L12 4.5l2.5 3', 'M12 15.5L6.5 13', 'M12 14l5.5-1.5'],
  },
  radio: {
    circles: [{ cx: 12, cy: 12, r: 1.8 }],
    paths: [
      'M8.5 8.5a5 5 0 0 0 0 7',
      'M15.5 8.5a5 5 0 0 1 0 7',
      'M5.6 5.6a9 9 0 0 0 0 12.8',
      'M18.4 5.6a9 9 0 0 1 0 12.8',
    ],
  },
  zap: {
    paths: ['M13 2.5L4.5 13.5H12l-1 8 8.5-11H12l1-8z'],
  },
  power: {
    paths: ['M12 3v8.5', 'M6.8 6.4a8 8 0 1 0 10.4 0'],
  },
  plus: {
    paths: ['M12 5v14', 'M5 12h14'],
  },
  trash: {
    paths: [
      'M4 6.5h16',
      'M9.5 6.5V4.8A1.3 1.3 0 0 1 10.8 3.5h2.4a1.3 1.3 0 0 1 1.3 1.3v1.7',
      'M6.5 6.5l.8 12.5a1.8 1.8 0 0 0 1.8 1.7h5.8a1.8 1.8 0 0 0 1.8-1.7l.8-12.5',
      'M10 11v5.5',
      'M14 11v5.5',
    ],
  },
  link: {
    paths: [
      'M10 13a4.5 4.5 0 0 0 6.4.4l2.2-2.2a4.5 4.5 0 0 0-6.4-6.4L10.8 6.2',
      'M14 11a4.5 4.5 0 0 0-6.4-.4l-2.2 2.2a4.5 4.5 0 0 0 6.4 6.4l1.4-1.4',
    ],
  },
  unlink: {
    paths: [
      'M16.5 14l2.1-2.1a4.5 4.5 0 0 0-6.4-6.4L10.1 7.6',
      'M7.5 10l-2.1 2.1a4.5 4.5 0 0 0 6.4 6.4l2.1-2.1',
      'M4.5 4.5l15 15',
    ],
  },
  keyboard: {
    rects: [{ x: 2.5, y: 6, width: 19, height: 12, rx: 2 }],
    paths: [
      'M6.5 10h.5',
      'M10 10h.5',
      'M13.5 10h.5',
      'M17 10h.5',
      'M8 14h8',
    ],
  },
  shield: {
    paths: [
      'M12 3l7.5 3.2v5.4c0 4.6-3.2 8.4-7.5 9.6-4.3-1.2-7.5-5-7.5-9.6V6.2L12 3z',
    ],
  },
  sparkles: {
    paths: [
      'M12 3l1.7 4.8L18.5 9.5l-4.8 1.7L12 16l-1.7-4.8-4.8-1.7 4.8-1.7L12 3z',
      'M18.5 15l.8 2.2 2.2.8-2.2.8-.8 2.2-.8-2.2-2.2-.8 2.2-.8.8-2.2z',
      'M5.5 15.5l.6 1.6 1.6.6-1.6.6-.6 1.6-.6-1.6-1.6-.6 1.6-.6.6-1.6z',
    ],
  },
  'volume-x': {
    paths: [
      'M11 5L6.5 8.5H3.5v7h3L11 19V5z',
      'M15.5 9.5l5 5',
      'M20.5 9.5l-5 5',
    ],
  },
  'volume-2': {
    paths: [
      'M11 5L6.5 8.5H3.5v7h3L11 19V5z',
      'M15.2 9.2a4 4 0 0 1 0 5.6',
      'M18.2 6.8a7.4 7.4 0 0 1 0 10.4',
    ],
  },
  sliders: {
    paths: [
      'M4 7h4',
      'M12 7h8',
      'M10 5v4',
      'M4 12h10',
      'M18 12h2',
      'M16 10v4',
      'M4 17h5',
      'M13 17h7',
      'M11 15v4',
    ],
  },
  activity: {
    paths: ['M3 12h3.5l2.5-6.5 4.5 13 2.5-6.5H21'],
  },
  refresh: {
    paths: [
      'M20 11a8 8 0 0 0-14.2-4.8L4 8',
      'M4 4v4h4',
      'M4 13a8 8 0 0 0 14.2 4.8L20 16',
      'M20 20v-4h-4',
    ],
  },
  x: {
    paths: ['M6.5 6.5l11 11', 'M17.5 6.5l-11 11'],
  },
  layers: {
    paths: [
      'M12 3.5L3.5 8 12 12.5 20.5 8 12 3.5z',
      'M3.5 12.2L12 16.7l8.5-4.5',
      'M3.5 16.2L12 20.7l8.5-4.5',
    ],
  },
  copy: {
    rects: [{ x: 9, y: 9, width: 11, height: 11, rx: 2 }],
    paths: ['M6 15H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h8a2 2 0 0 1 2 2v1'],
  },
  'check-circle': {
    circles: [{ cx: 12, cy: 12, r: 9 }],
    paths: ['M8.5 12.4l2.4 2.4 4.8-5.1'],
  },
  'alert-triangle': {
    paths: [
      'M10.4 4.4L3.3 17a1.8 1.8 0 0 0 1.6 2.7h14.2a1.8 1.8 0 0 0 1.6-2.7L13.6 4.4a1.8 1.8 0 0 0-3.2 0z',
      'M12 9.5v4',
      'M12 16.5v0.2',
    ],
  },
  'arrow-up-right': {
    paths: ['M7 17L17 7', 'M8.5 7H17v8.5'],
  },
  moon: {
    paths: ['M20 14.8A8 8 0 1 1 9.2 4a6.5 6.5 0 0 0 10.8 10.8z'],
  },
  sun: {
    circles: [{ cx: 12, cy: 12, r: 4 }],
    paths: [
      'M12 2.5v2',
      'M12 19.5v2',
      'M4.9 4.9l1.4 1.4',
      'M17.7 17.7l1.4 1.4',
      'M2.5 12h2',
      'M19.5 12h2',
      'M4.9 19.1l1.4-1.4',
      'M17.7 6.3l1.4-1.4',
    ],
  },
  maximize: {
    paths: [
      'M8 3.5H4.5a1 1 0 0 0-1 1V8',
      'M16 3.5h3.5a1 1 0 0 1 1 1V8',
      'M20.5 16v3.5a1 1 0 0 1-1 1H16',
      'M3.5 16v3.5a1 1 0 0 0 1 1H8',
    ],
  },
  minimize: {
    paths: [
      'M3.5 8.5H8a.5.5 0 0 0 .5-.5V3.5',
      'M20.5 8.5H16a.5.5 0 0 1-.5-.5V3.5',
      'M15.5 20.5V16a.5.5 0 0 1 .5-.5h4.5',
      'M8.5 20.5V16a.5.5 0 0 0-.5-.5H3.5',
    ],
  },
  'chevron-down': {
    paths: ['M6 9l6 6 6-6'],
  },
  'audio-split': {
    circles: [
      { cx: 19, cy: 7, r: 2 },
      { cx: 19, cy: 17, r: 2 },
    ],
    paths: [
      'M8.5 7.5L5.5 10H3v4h2.5l3 2.5V7.5z',
      'M10.8 12h1.7c1.8 0 2.2-5 4.5-5',
      'M10.8 12h1.7c1.8 0 2.2 5 4.5 5',
    ],
  },
};
