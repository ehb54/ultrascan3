# UltraScan User Advisory Panel: web pages

This branch holds only the static pages of the UltraScan User Advisory Panel, served by GitHub Pages. It shares no history with the UltraScan code.

**Status: draft for review.** Every page carries a "Draft for review" notice and a `noindex` tag, so search engines leave it alone until the panel is announced.

## Pages

| File | Page |
|---|---|
| `index.html` | What the panel is, why it exists, and who can join |
| `members.html` | What members do and the time it takes; confidentiality; privacy in usability sessions; recognition |
| `cycle.html` | The annual cycle, the scoring rule, and where roadmaps and reports will appear |
| `join.html` | How to join, what we ask, and how we handle members' information |

`css/common.css` and the images come unchanged from the UltraScan website, so the pages look like the rest of the site. `css/panel.css` holds the few additions, including a narrow-screen layout for phones.

## Editing

- **Shared blocks.** Each page repeats the same header and sidebar, draft notice and footer, marked `BEGIN SHARED ...` / `END SHARED ...` (and `BEGIN DRAFT NOTICE`). If you change one of these blocks, change it in all four pages.
- **Links.** Keep links relative (`members.html`, `css/panel.css`), never starting with `/`. The site is served from a sub-path.
- **Check before you push:**
  ```
  perl tools/check-pages.pl
  ```
  It reports:
  - shared blocks that differ between pages;
  - local links, images or stylesheets that don't exist;
  - links starting with `/`;
  - unbalanced tags.
- **When the panel is announced:**
  - remove the draft notice block and the `noindex` line from every page;
  - replace the e-mail paragraph in `join.html` with the interest-form link (instructions are in a comment there).

## What never goes in this repository

This repository is public. Never commit:
- survey responses or contact details;
- the names of members who have not agreed in writing to be listed;
- anything a member's organization has not cleared.

Published results are aggregates only. No breakdown covers fewer than five labs.

## Planned

Each year's roadmap will be added under `roadmaps/<year>/`:
- the score table;
- the lab-coded, anonymized inputs;
- the effort estimates;
- the scoring script.

With those, anyone can reproduce the ranking.

## Contact

support@aucsolutions.com
