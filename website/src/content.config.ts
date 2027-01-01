import { defineCollection } from 'astro:content';
import { glob } from 'astro/loaders';
import { z } from 'astro/zod';

const articles = defineCollection({
  loader: glob({ pattern: '*.md', base: './src/content/articles' }),
  schema: z.object({
    title: z.string().max(70),
    description: z.string().min(70).max(165),
    published: z.coerce.date(),
    updated: z.coerce.date().optional(),
    order: z.number(),
    picture: z.string(), // A file in src/assets/scenes, without .png
    sources: z.array(z.object({ title: z.string(), url: z.url() })).default([]),
  }),
});

export const collections = { articles };
