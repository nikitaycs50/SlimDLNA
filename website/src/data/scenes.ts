// The drawn films of the demo library. They are the pictures of this website
import { getImage } from 'astro:assets';
import type { ImageMetadata } from 'astro';

const files = import.meta.glob<{ default: ImageMetadata }>('../assets/scenes/*.png', { eager: true });
export const scene = (name: string) => files[`../assets/scenes/${name}.png`].default;

// A tiny copy, blurred by the page: the light that the picture throws on the wall
export const light = async (name: string) => (await getImage({ src: scene(name), width: 48, format: 'webp', quality: 80 })).src;
