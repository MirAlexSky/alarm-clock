# Alarm Clock maintainer guide

## Application development

- Use the [Time design system](docs/design-system/README.md) as the source of truth for the interface. The [original UX specification](docs/ux/timer-ux-spec.md) provides background.
- Use the fork's [storage format](docs/design-system/implementation.md#time-and-storage) as the baseline for future releases. Keep settings, saved entries, and active runs readable across updates.
- To update a per-user installation at `~/.local/opt/alarm-clock-applet`, use the [command in the README](README.md#update-a-per-user-installation). It updates the application and the per-user GNOME extension in one run.
- Write source strings, comments, and project documentation in English. Keep Russian text in localization resources and localized pages. Add a Russian translation for each new user-facing string and verify it in both locales.

## Public README on GitHub

- Write for new Linux users. Start with the app icon, a brief description, a screenshot of the running app with sample data, and quick links to the website, installation, the GNOME extension, and the D-Bus API. Describe features through familiar use cases.
- Keep the fork's commands, first-run walkthrough, build and update instructions, and GNOME and D-Bus reference current. Verify interface labels against the app. Explain where to choose the interface language and how to apply the change without listing the supported languages.
- Use emoji sparingly alongside descriptive text. Preserve section anchors linked from the site and other documentation. Preview the README at narrow and wide widths and check its links, images, and anchors.
- Direct contributors to the fork's pull requests. Keep website structure and publishing details in the maintainer guide.

## Project website

- Maintain the static HTML and CSS site with an [English home page](docs/index.html) and a [Russian version](docs/ru/index.html). Update both versions together and preserve the language switcher, `lang` attributes, and `hreflang` links.
- Follow the Time design system. Use the [shared site stylesheet](docs/site/style.css) and the same [application screenshot](docs/screenshots/timers.png) as the README. Show timers, stopwatches, and alarms, and link to the fork's README sections for installation, GNOME, and D-Bus.
- To preview locally, run `python3 -m http.server 8000 --bind 127.0.0.1 --directory docs` from the repository root. Check both languages at widths from 320 to 1440 px in light, dark, and high-contrast themes. Verify keyboard focus, image descriptions, links, and asset loading. Use relative paths so pages and assets also work under `/alarm-clock/`.
- For [GitHub Pages publishing](https://docs.github.com/en/pages/getting-started-with-github-pages/configuring-a-publishing-source-for-your-github-pages-site), the `MirAlexSky/alarm-clock` fork uses **Deploy from a branch**, `master`, and `/docs`. Keep `docs/.nojekyll` and review the public contents of `/docs` before publishing. After publishing, check the [English home page](https://miralexsky.github.io/alarm-clock/) and the [Russian version](https://miralexsky.github.io/alarm-clock/ru/).
