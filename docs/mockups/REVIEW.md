# Prototype review, 2026-12-26

Reviewed against design-critique, accessibility (WCAG 2.1 AA) and UX-copy checklists, by Claude. No user testing.

## Found and fixed

| Severity | Finding | Fix |
|---|---|---|
| Critical | No stars drew: data was not sorted brightest first | Sorted; same order as `stars.bin` |
| Critical | On-screen keyboard ran 86 px off the panel on every typing screen | Typing screens are full screen, without the status bar |
| Critical | On/off switches drew as thin lines | Given a box |
| Major | Text of 20 px is about 1.7 mm on this 294 ppi panel | Smallest text 24 px, body 28 px |
| Major | Forgetting a network had no confirmation | Dialog naming the network and the consequence |
| Major | Keyboard could reach controls behind the dialog and the map behind full pages | Made inert |
| Major | Night mode was a filter: low contrast, large bright blocks | Own palette; selected buttons dim with a thick border |
| Major | Tracking arrow and numbers were fixed artwork | Computed from where the tablet points; "On target" state |
| Major | Pan, zoom and leaving Follow were not designed | Drag, wheel, +/- buttons, Follow toggle |
| Major | Update had no failure state, though the satellite server does fail | Failure and cancel states that keep the old data |
| Moderate | Dock repeated the status bar's GPS | Replaced by Follow |
| Moderate | Status items looked like labels | Each opens its screen |
| Moderate | No empty states for search, scan and saved networks | Added, each saying what to do |
| Minor | "Aligned 0 min ago", "M4 (set)" | "Aligned just now", "M4 · below" |
| Minor | Keyboard focus jumped between controls sharing an action | Focus kept by position |
| Minor | Password screen showed "null" when opened directly | Fixed |

## Checked

- Scripted, every screen with and without faults, day and night: nothing outside 1280 x 720, no target under 86 px inside the device (the phone web page excluded), no text under 24 px, lowest text contrast 6.5:1 by day and 5.1:1 at night.
- 27 scripted flows pass (`tests/flows.js`): search, guide, align, Wi-Fi add, forget and scan, password rules, updates, phone page, location entry, calibration, night, follow, zoom.
- Real mouse tap on a star and drag of the sky.

## Not checked

- A screen reader, on the phone page or elsewhere. The tablet firmware will have none.
- Keyboard order screen by screen; 200 % browser zoom; colour-vision simulation.
- Contrast of graphics (stars, lines); only text was measured.
- Anything on the real panel: glare, night brightness, finger accuracy, pinch.

## Open design questions

- Keyboard keys are 88 px high and about 118 px wide. Usability with cold fingers is unknown.
- Search shows three matches while typing; "All results" shows the rest.
- Whether a user can sight a star along the top edge accurately enough (roadmap milestone 3).
- Scrolling lists will be slower on the tablet than in a browser at about 12 frames a second.
