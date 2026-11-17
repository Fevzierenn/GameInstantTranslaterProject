# Prepared Review Panel Usability Repair

Decision: 2026-11-13, following the user's report that the delivered local prototype looks unhealthy. Architecture selected and runtime developer message explicitly identifies `gpt-6-astra`. This is a repair of the existing offline review tool, not acceptance of the intended real-time game translator. Implementation is routed to Sol. Existing native media/OCR evidence and prepared translation identities remain authoritative.

## Diagnosis from current code and saved evidence

- `ReviewSession.index = 0` opens the known blank observation. Its raw OCR is a false positive and the reviewed source is empty, so the first visible actions cannot deliver a translation. All observations should remain available, but this is a poor initial selection for a prepared demonstration.
- At the observed 1536x864 screen, the panel chooses a 784-pixel client height and computes `preview_height = 134`. A 1080-pixel image is then integer-subsampled by nine, producing only 120 pixels of image height. Expanding its containing label does not enlarge that image. The test that buttons fit inside the client missed this content-usability failure.
- Rendering uses dimensions captured at startup. There is no resize handler; the ROI also uses a fixed 1100-pixel target despite a 900-pixel permitted window minimum. A resized window can retain tiny imagery or clip the strip.
- Raw OCR, the corrected editor, two separate action buttons, long warning text, English correction provenance, context controls and import/export commands compete in the primary flow. Raw observations are necessary evidence, but making every diagnostic primary obscures the task.
- The visible scene-reset button increments the scene identity. Every supplied prepared entry belongs to the first scene, so this apparently ordinary control makes the examples unavailable without a clear recovery action. The underlying invalidation rule is correct; its placement is unhelpful.
- The visible user-session window predates the final layout change. The earlier result recorded test completion while actual desktop screenshot/click-through verification was unresolved. These facts support repairing delivery and layout, not asserting that the user's report is contradicted by tests.

The larger product gap remains: the tool shows six selected stills and five authored translations; it does not process arbitrary video continuously or call a translation engine. Repairing this panel must not be presented as solving that gap.

## Chosen minimal repair

Preserve the versioned manifest, `ReviewSession` request/binding contract, normalization, original raw OCR, assistant correction provenance, bounded imports and translation lookup behavior. No source text, translation text or saved observation is changed by this repair. No new OCR call, dependency, model, network service or live capture is required.

At startup, select the first nonempty seeded source. With this supplied bundle that is the second observation. Selection is a usability choice, not a new OCR confidence or visibility classifier. Keep the full sample list and previous/next navigation, including the blank observation. An explicitly empty source has a short empty-state explanation and an unavailable primary action.

Use a clear title such as `Video örnekleri` and a short persistent mode line: `Hazırlanmış çeviriler · Canlı çeviri değil`. Show the current observation count and requested video position without presenting that position as exact source PTS. Keep the initial source unconfirmed and Turkish empty.

The primary flow is image -> editable English -> one explicit **Onayla ve Türkçeyi göster** action -> Turkish. The action synchronizes current editor contents, calls the existing confirmation operation and then the exact prepared lookup. Its text explicitly conveys confirmation. Rendering, selection, resize and bundle loading must never trigger confirmation or translation automatically.

Place a sizeable frame view and compact English/Turkish review column side by side when space permits, with a readable subtitle strip across the available width. Keep the primary action and previous/next controls visible. Use a short source-origin label (`Görüntüden incelenmiş taslak` or `Ham OCR`) and concise action status. The original detailed provenance remains available through a collapsed details area.

Move raw OCR and import/export commands into optional details. Remove the scene-reset action from the primary UI; keeping the underlying model API for future/provider tests is sufficient. The smallest repair may omit that action from the UI entirely. If exposed in details, explain that it makes previous prepared translations unavailable and provide an explicit, user-invoked fresh-session restart. Never silently reset or discard editor state to recover a lookup miss.

## Layout and ownership constraints

Layout uses the current widget/client dimensions. A debounced Tk `Configure` handler updates preview sizes on the owner thread. Retain the validated original image for rescaling; do not repeatedly read files, invoke OCR or mutate confirmation while resizing. Release old Tk image references when the next image replaces them; retain only the current original and displayed derivatives.

Preserve aspect ratio and fit the image within its allocated area. Useful target checks are at least 640x360 for the main frame at an approximately 1180x784 client and at least 320x180 at an approximately 900x620 client, while keeping the source, Turkish and primary/navigation controls accessible. These are repair acceptance targets, not universal guarantees for every DPI. If the chosen minimum window cannot fit the content, provide a deliberate responsive arrangement or scrolling instead of hiding controls.

The subtitle strip must fit the current available width and have a bounded height. It must show the selected region without silently cutting its edges. Existing PPM/image bounds and exact source-image hash checks remain in force. On a changed/missing frame, preserve the current fail-closed rule: never permit confirmation of old visible pixels against a new sample identity.

## Acceptance and reporting

Extend the opt-in app-owned Tk smoke to exercise the actual production layout and callbacks at both the default and a smaller client size. Assert meaningful displayed image dimensions as well as widget visibility, correct aspect ratio/bounds, resize response, initial useful selection, initial absence of confirmation/Turkish, one-action confirmation and lookup, edit invalidation, unavailable unmatched source, access to the blank observation, optional raw OCR visibility and changed-image failure behavior. Keep callback-exception trapping and own-window cleanup.

Existing headless tests continue to cover binding/provenance and scene/context invalidation. GUI changes do not justify rerunning the native media export or recognition comparison. Use generated fixtures in engineering tests and preserve the real bundle's hashes.

Attempt a task-specific visual review through the supported desktop tool when its target is reliable. A screenshot of an occluding terminal does not verify the Tk panel and must not be used for coordinate input. If visual capture remains unreliable, state that limit and report the app-owned rendered-layout/action evidence separately. Do not mark the intended game translator complete or describe the repair as proven healthy solely because unit tests pass.

## Implementation and verification result

Sol implemented the repair without changing the manifest, request/binding API or prepared source/translation data. The initial nonempty selection remains unconfirmed and Turkish empty. One explicit primary action confirms the current source and looks up its exact prepared result. Raw OCR, provenance and import/export live in optional details; details replace the left preview pane while leaving the subtitle strip and primary review controls accessible. A deliberate fresh-session action restores original scene identity and seeded sources; it does not silently recover mismatches.

Display images now resize from retained, bounded RGB bytes on the Tk owner thread. The first attempted combined Tk zoom/subsample implementation was rejected after an actual 800-pixel image overflowed its 788-pixel canvas and coarse block enlargement was observed. The replacement nearest-neighbor renderer has exact destination bounds and preserves source endpoints. It performs no source reread or OCR during resize; exported image hashes remain unchanged. Turkish label encoding loss during implementation was also caught and corrected before launch, with regression assertions.

Independent Sol review passed **23 headless tests and 97 app-owned Tk assertions**, including actual widget callbacks, unconfirmed initial state, one-action exact lookup, edit/navigation clearing, blank observation access, collapsed/expanded details, scene recovery, current/next image mutation failure, Unicode labels, source detail/edge pixel fixtures and resizing back to the original dimensions. The generated fixtures contain no supplied dialogue and the test uses no OS automation, screenshot capture, media decoding or provider call.

| Actual client | Main frame | Subtitle strip |
| --- | --- | --- |
| 1180x784 | 788x443 | 1152x60 |
| 900x740 | 508x285 | 872x45 |
| 761x700 | 369x207 | 733x38 |
| 760x560 | 368x207 | 732x38 |

The original main image was 120 pixels tall at the first client size. These actual rendered dimensions and action checks address specific prior defects; they are not exhaustive DPI testing or user acceptance. The coordinator separately verified all five existing prepared matches, edit invalidation and unmatched-source behavior against the unchanged real bundle SHA-256 `940c45ddb9619a0ba822fe7276f3f107a29f773c6f4a621b01a92270354f215f`.

The updated window was launched in the user session with the distinct title `Altyazı örnek inceleme — güncel görünüm`; the desktop inventory returned that window. Supported screenshot capture still returned an occluding terminal/screensaver instead of the Tk contents. No coordinates or blind app input were used, and no desktop visual acceptance pass is claimed. Existing windows were not terminated. No native code, recognition candidate, dependency, network configuration, source media, prepared source or translation was changed; no new OCR, commit or push occurred.

The larger product gap remains open: there is no genuine arbitrary-text translation provider or continuous/live video translation integration. This repair improves the existing sample inspection tool and corrects its delivery/status description; it does not complete the game translator.

## Subsequent user-reported evidence

On 2026-11-13, the user reported that all six examples except the first look good and healthy. Record this as positive usability feedback for the five prepared subtitle examples in that setup. The first is the preserved blank/false-positive observation and remains excluded from that positive feedback. Do not reinterpret the report as raw OCR accuracy or independent Turkish-quality validation: the displayed sources include assistant corrections and translations are prepared. Automatic-provider, full-video and live PS5 gates remain open; the desktop capture tool's visual-verification limitation is separate from this direct user report.
