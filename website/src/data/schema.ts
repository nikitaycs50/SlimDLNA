// Structured data (JSON-LD). Every page describes itself and points to the same
// website and author, so that search engines see one connected whole
import { pages, site } from './site';

const WEBSITE = `${site.url}/#website`;
const AUTHOR = `${site.url}/#author`;
export const author = { '@id': AUTHOR };

interface Page { title: string; description: string; url: string; image: string; type?: string; about?: object[]; crumb?: string }

export function graph({ title, description, url, image, type = 'WebPage', about = [], crumb }: Page) {
  const path = url.slice(site.url.length);
  const section = pages.find((page) => page.href !== path && path.startsWith(page.href));
  const crumbs = [{ name: 'Home', item: `${site.url}/` }, ...(section ? [{ name: section.label, item: site.url + section.href }] : []),
    { name: crumb ?? pages.find((page) => page.href === path)?.label ?? title, item: url }];
  return {
    '@context': 'https://schema.org',
    '@graph': [
      { '@type': 'WebSite', '@id': WEBSITE, name: site.name, alternateName: 'SlimDLNA.com', url: `${site.url}/`, description: site.description, inLanguage: 'en', publisher: author },
      { '@type': 'Person', '@id': AUTHOR, name: 'NikitaY', url: 'https://nikitay.com/', sameAs: ['https://github.com/nikitaycs50'] },
      { '@type': type, '@id': `${url}#page`, url, name: title, description, inLanguage: 'en', isPartOf: { '@id': WEBSITE },
        primaryImageOfPage: { '@type': 'ImageObject', url: image, width: 1200, height: 630 },
        ...(path === '/' ? {} : { breadcrumb: { '@id': `${url}#breadcrumb` } }) },
      ...(path === '/' ? [] : [{ '@type': 'BreadcrumbList', '@id': `${url}#breadcrumb`,
        itemListElement: crumbs.map((entry, i) => ({ '@type': 'ListItem', position: i + 1, ...entry })) }]),
      ...about,
    ],
  };
}
