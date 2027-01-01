import fs from 'node:fs';
import { defineConfig } from 'astro/config';
import sitemap from '@astrojs/sitemap';

// The date of the last change tells search engines which articles to read again
function lastChange(url) {
  const file = new URL(`./src/content/articles/${url.split('/').at(-2)}.md`, import.meta.url);
  if (!url.includes('/articles/') || !fs.existsSync(file)) return undefined;
  const text = fs.readFileSync(file, 'utf8');
  return (text.match(/^updated: (\S+)/m) ?? text.match(/^published: (\S+)/m))?.[1];
}

export default defineConfig({
  site: 'https://slimdlna.com',
  // Every page is a folder with an index.html, and every link ends with a slash.
  // Cloudflare Pages redirects /get to /get/ by itself
  trailingSlash: 'always',
  build: { format: 'directory' },
  compressHTML: true,
  integrations: [sitemap({ serialize: (item) => ({ ...item, lastmod: lastChange(item.url) }) })],
  markdown: { shikiConfig: { theme: 'night-owl' } },
});
