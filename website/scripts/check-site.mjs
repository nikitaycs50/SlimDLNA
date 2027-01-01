// Checks the built website: run "npm run build" first, then "npm test"
import fs from 'node:fs';
import path from 'node:path';

const dist = new URL('../dist/', import.meta.url).pathname;
const site = 'https://slimdlna.com';
const files = fs.readdirSync(dist, { recursive: true }).filter((file) => file.endsWith('.html'));
const problems = [];
const seen = { title: new Map(), description: new Map() };
const ids = new Map(files.map((file) => [file, new Set([...read(file).matchAll(/\sid="([^"]+)"/g)].map((m) => m[1]))]));

function read(file) { return fs.readFileSync(path.join(dist, file), 'utf8'); }
function decode(text) { return text.replace(/&#39;/g, "'").replace(/&quot;/g, '"').replace(/&#38;|&amp;/g, '&'); }

for (const file of files) {
  const html = read(file);
  const problem = (text) => problems.push(`${file}: ${text}`);
  const page = new URL(file.replace(/index\.html$/, ''), `${site}/`);

  for (const [, attribute, raw] of html.matchAll(/\s(href|src)="([^"]*)"/g)) {
    const url = new URL(decode(raw), page);
    if (url.origin !== site) continue;
    const target = decodeURIComponent(url.pathname);
    const isFile = /\.[a-z0-9]+$/i.test(target);
    if (!isFile && !target.endsWith('/')) problem(`${attribute} without trailing slash: ${raw}`);
    const local = isFile ? target.slice(1) : `${target.slice(1)}index.html`;
    if (!fs.existsSync(path.join(dist, local))) problem(`missing target: ${raw}`);
    else if (url.hash && !ids.get(local)?.has(decodeURIComponent(url.hash.slice(1)))) problem(`missing anchor: ${raw}`);
  }

  if ((html.match(/<h1[\s>]/g) ?? []).length !== 1) problem('needs exactly one h1');
  for (const [image] of html.matchAll(/<img\s[^>]*>/g)) if (!/\salt(=|\s|>)/.test(image)) problem(`image without alt: ${image.slice(0, 80)}`);
  const levels = [...html.matchAll(/<h([1-6])[\s>]/g)].map((m) => Number(m[1]));
  levels.forEach((level, i) => { if (level > (levels[i - 1] ?? 0) + 1) problem(`heading h${level} after h${levels[i - 1] ?? 0}`); });
  if (file === '404.html') continue;

  // What search engines and shared links show
  const meta = (name) => decode(html.match(new RegExp(`<meta (?:name|property)="${name}" content="([^"]*)"`))?.[1] ?? '');
  for (const name of ['robots', 'og:type', 'og:title', 'og:description', 'og:image', 'og:image:alt', 'twitter:card', 'twitter:image']) if (!meta(name)) problem(`no ${name}`);
  if (meta('og:url') !== page.href) problem(`og:url is ${meta('og:url')}`);
  if (!meta('robots').includes('max-image-preview:large')) problem('robots does not allow large previews');
  if (!meta('og:image').startsWith(`${site}/`) || !fs.existsSync(path.join(dist, new URL(meta('og:image')).pathname))) problem(`missing picture: ${meta('og:image')}`);

  const schemas = [...html.matchAll(/<script type="application\/ld\+json">(.*?)<\/script>/gs)].flatMap((m) => JSON.parse(m[1])['@graph']);
  const types = schemas.map((item) => item['@type']);
  const defined = new Set(schemas.map((item) => item['@id']));
  const isArticle = /^articles\/.+\/index\.html$/.test(file);
  for (const type of ['WebSite', 'Person', file === 'index.html' ? 'SoftwareApplication' : 'BreadcrumbList', ...(isArticle ? ['Article'] : [])]) if (!types.includes(type)) problem(`no structured data for ${type}`);
  (function references(value) {
    if (!value || typeof value !== 'object') return;
    const keys = Object.keys(value);
    if (keys.length === 1 && keys[0] === '@id' && !defined.has(value['@id'])) problem(`structured data refers to unknown ${value['@id']}`);
    Object.values(value).forEach(references);
  })(schemas);
  for (const { name, acceptedAnswer } of schemas.find((item) => item['@type'] === 'FAQPage')?.mainEntity ?? []) if (!decode(html).includes(`>${name}</h3>`) || !decode(html).includes(`>${acceptedAnswer.text}</p>`)) problem(`question is not on the page: ${name}`);

  const canonical = html.match(/<link rel="canonical" href="([^"]+)"/)?.[1];
  if (canonical !== page.href) problem(`canonical is ${canonical}, expected ${page.href}`);
  const values = { title: html.match(/<title>(.*?)<\/title>/s)?.[1], description: html.match(/<meta name="description" content="([^"]*)"/)?.[1] };
  for (const [name, limit] of [['title', 62], ['description', 160]]) {
    const value = decode(values[name] ?? '');
    if (!value || value.length > limit) problem(`${name} has ${value.length} characters`);
    if (seen[name].has(value)) problem(`same ${name} as ${seen[name].get(value)}`);
    seen[name].set(value, file);
  }
}

const sitemap = read('sitemap-0.xml');
for (const [, url] of sitemap.matchAll(/<loc>(.*?)<\/loc>/g)) if (!url.endsWith('/')) problems.push(`sitemap: ${url}`);
if ((sitemap.match(/<loc>/g) ?? []).length !== files.length - 1) problems.push('sitemap: number of pages differs');
if ((sitemap.match(/<lastmod>/g) ?? []).length !== files.filter((file) => /^articles\/.+\/index/.test(file)).length) problems.push('sitemap: dates of the articles are missing');

console.log(problems.length ? problems.join('\n') : `${files.length} pages checked, no problems`);
process.exit(problems.length ? 1 : 0);
