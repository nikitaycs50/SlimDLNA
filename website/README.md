# slimdlna.com

The website of SlimDLNA, built with [Astro](https://astro.build/) as static files.

```bash
npm install
npm run dev      # http://localhost:4321/, updates while you edit
npm run build    # creates dist/
npm test         # checks links, trailing slashes, search engine data and the sitemap in dist/
npm run check    # checks types
```

Needs Node.js 22.23.4 or later.

## Where things are

| What | Where |
|---|---|
| Articles | `src/content/articles/*.md`. A new file becomes a new page by itself. `picture` names its film |
| Films, the pictures of the website | `src/assets/scenes/`. Each page takes the color of its film (`glow`) |
| Colors and fonts | `src/styles/global.css` |
| Pages | `src/pages/` |
| Version number, GitHub address, menu | `src/data/site.ts` |
| Television on the home page | `src/components/Television.astro` |
| Screenshots | `src/assets/shots/` |
| Redirects and security headers | `public/_redirects`, `public/_headers` |

All addresses end with a slash, such as `/get/`. Write links the same way: `npm test` finds those without.

## Search engines and shared links

Most of it happens by itself, and `npm test` fails if something is missing:

- **Title and description** of each page are in the first line of its `<Base>`, and for articles at the top of the file. At most 62 and 160 characters.
- **Share images** are made during the build from the film and the headline (`src/pages/og/`). The headlines of pages are in `covers` in `src/data/site.ts`. The home page uses `public/og.png`.
- **Structured data** (JSON-LD) is in `src/data/schema.ts`. Articles, the program and the questions on the home page add their own.
- **After changing an article**, add `updated: 2027-02-01` with the date below `published`. It appears on the page, in the structured data and in the sitemap.

## Publish on Cloudflare Pages

1. In the Cloudflare dashboard, create a Pages project and connect the GitHub repository.
2. Use these settings:

   | Setting | Value |
   |---|---|
   | Production branch | `main` |
   | Framework preset | Astro |
   | Root directory | `website` |
   | Build command | `npm run build && npm test` |
   | Build output directory | `dist` |

   The Node.js version comes from `.nvmrc`.
3. Under **Custom domains**, add `slimdlna.com`.
4. To redirect `www.slimdlna.com` to `slimdlna.com`, follow [Cloudflare's guide](https://developers.cloudflare.com/pages/how-to/www-redirect/). A rule in `_redirects` cannot do that.
5. Submit `https://slimdlna.com/sitemap-index.xml` in Google Search Console and Bing Webmaster Tools.

Every push to `main` then updates the website.
