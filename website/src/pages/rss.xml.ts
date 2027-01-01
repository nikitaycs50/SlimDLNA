import rss from '@astrojs/rss';
import { getCollection } from 'astro:content';
import { site } from '../data/site';

export async function GET() {
  const articles = await getCollection('articles');
  return rss({
    title: 'SlimDLNA articles',
    description: 'Own your movies and stream them at home',
    site: site.url,
    trailingSlash: true,
    items: articles.sort((a, b) => a.data.order - b.data.order).map(({ id, data }) => ({
      title: data.title, description: data.description, pubDate: data.published, link: `/articles/${id}/`,
    })),
  });
}
