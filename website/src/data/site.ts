export const site = {
  name: 'SlimDLNA',
  url: 'https://slimdlna.com',
  version: '2.0.0',
  github: 'https://github.com/nikitaycs50/SlimDLNA',
  description: 'SlimDLNA is a free, open source media server for the Mac. It streams the videos on your disk to any DLNA TV, even an old one.',
};

export const pages = [
  { href: '/features/', label: 'Features' },
  { href: '/how-to/', label: 'How-to' },
  { href: '/supported/', label: 'Supported TVs' },
  { href: '/articles/', label: 'Articles' },
];

// Headline and film of each page, for its light and the picture in shared links.
// Articles bring their own
export const covers: Record<string, { title: string; film: string }> = {
  '/features/': { title: 'One small server, three ways to run it', film: 'birthday' },
  '/get/': { title: 'Get SlimDLNA, the free DLNA server for your Mac', film: 'beach' },
  '/how-to/': { title: 'How to watch your videos with SlimDLNA', film: 'snow' },
  '/supported/': { title: 'Supported TVs and formats', film: 'city' },
  '/articles/': { title: 'Own your films. Watch them anywhere at home.', film: 'alps' },
};
