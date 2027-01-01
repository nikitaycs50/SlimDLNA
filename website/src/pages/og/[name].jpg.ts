// The picture that appears when somebody shares a link: the film of the page with its headline
import fs from 'node:fs/promises';
import path from 'node:path';
import { getCollection } from 'astro:content';
import satori from 'satori';
import sharp from 'sharp';
import { covers } from '../../data/site';

export async function getStaticPaths() {
  const articles = (await getCollection('articles')).map(({ id, data }) => ({ name: `articles-${id}`, title: data.title, film: data.picture }));
  const pages = Object.entries(covers).map(([href, cover]) => ({ name: href.replaceAll('/', ''), ...cover }));
  return [...pages, ...articles].map(({ name, ...props }) => ({ params: { name }, props }));
}

const box = (style: object, children: unknown) => ({ type: 'div', props: { style: { display: 'flex', ...style }, children } });

export async function GET({ props }: { props: { title: string; film: string } }) {
  const font = await fs.readFile(path.resolve('node_modules/@fontsource/funnel-display/files/funnel-display-latin-600-normal.woff'));
  const text = await satori(box({ width: 1200, height: 630, boxSizing: 'border-box', flexDirection: 'column', justifyContent: 'space-between', padding: '56px 64px', color: '#f5f6ff',
    backgroundImage: 'linear-gradient(rgba(17,21,43,.55), rgba(17,21,43,.1) 30%, rgba(17,21,43,.94) 82%)' }, [
    box({ alignItems: 'center', fontSize: 38, letterSpacing: '-.02em' }, [
      { type: 'svg', props: { width: 52, height: 52, viewBox: '0 0 32 32', style: { marginRight: 16 }, children: [
        { type: 'rect', props: { width: 32, height: 32, rx: 9, fill: '#f5f6ff' } },
        { type: 'path', props: { d: 'M11.5 8.5 L24 16 L11.5 23.5Z', fill: '#11152b', stroke: '#11152b', 'stroke-width': 2, 'stroke-linejoin': 'round' } }] } },
      'SlimDLNA']),
    box({ fontSize: props.title.length > 45 ? 68 : 80, lineHeight: 1.04, letterSpacing: '-.035em', maxWidth: 1000 }, props.title),
  ]) as never, { width: 1200, height: 630, fonts: [{ name: 'Funnel Display', data: font, weight: 600, style: 'normal' }] });
  const picture = await sharp(path.resolve(`src/assets/scenes/${props.film}.png`)).resize(1200, 630).composite([{ input: Buffer.from(text) }]).jpeg({ quality: 86 }).toBuffer();
  return new Response(new Uint8Array(picture), { headers: { 'Content-Type': 'image/jpeg' } });
}
