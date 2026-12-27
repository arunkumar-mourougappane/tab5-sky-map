# tab5-sky-map
A sky map for tab5 that allows to view objects in space.

For the M5Stack Tab5 with the M5Stack GPS/BDS Unit (SMA) on Port.A.

**Status: working, not yet checked against the real sky.** Point the tablet to see the stars, constellations, Sun, Moon, planets and eight satellites; tap or search for an object to see its details and be guided to it. Wi-Fi networks and location can be set on the tablet or from a phone. Progress and what is untested: [docs/05-roadmap.md](docs/05-roadmap.md).

- [Documentation](docs/README.md)
- [Screen mockups](docs/mockups/index.html)
- Build: `pio run` (see [docs/04-build.md](docs/04-build.md))

## Data credits

Mockups and future catalogs use the [HYG database](https://codeberg.org/astronexus/hyg) (CC BY-SA 4.0), [OpenNGC](https://github.com/mattiaverga/OpenNGC) (CC BY-SA 4.0) and constellation lines from [d3-celestial](https://github.com/ofrohn/d3-celestial) (BSD-3-Clause). `docs/mockups/sky-data.js` is derived data under those licences; the code is MIT.
