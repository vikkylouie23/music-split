# Design System: Guitar Stem Split

## 1. Visual Theme & Atmosphere

Guitar Stem Split should feel like a focused macOS audio workstation built for real practice and export work, not a generic plugin UI and not a marketing page dressed up as a tool. The visual baseline is the product that already exists in code today: near-black surfaces, cool cyan highlights, rounded instrument-like controls, and waveform-first content framing.

The design language sits between two reference points:

- Raycast: precise desktop-tool polish, low-noise dark surfaces, subtle borders, and disciplined hierarchy
- Spotify: immersive audio darkness, tactile playback controls, and content-first treatment where waveform and track state feel central

The blend is intentional:

- keep our current cyan identity instead of adopting Raycast red or Spotify green
- keep sentence-case controls instead of loud all-caps branding
- keep the interface feeling like a studio control surface, not a consumer entertainment app

The interface should read as:

- quiet
- technical
- trustworthy
- low-fatigue in long sessions
- slightly cinematic when audio is active

Design intent in one line:

`A dark control-room UI where waveform, transport state, and stem selection carry the emotional energy while the chrome stays restrained.`

## 2. Color Palette & Roles

These tokens should remain the source of truth unless the core app theme changes.

### Core Theme Tokens

- **Background / Deep Void**: `#0c0e12`
  Use for the app canvas and the deepest negative space.
- **Panel / Base Surface**: `#181c22`
  Use for standard containers, cards, and grouped tool areas.
- **Panel Alt / Recessed Surface**: `#13171d`
  Use for inset cards, transport wells, and subordinate regions.
- **Panel Raised / Active Surface**: `#1f242c`
  Use for slightly elevated controls and selected dark surfaces.
- **Accent / Signal Cyan**: `#00e5ff`
  Primary interactive accent. Use for focus, selected state, waveform emphasis, and important actions.
- **Accent Soft / Frost Cyan**: `#9cf4ff`
  Softer companion accent for active waveform strokes, knobs, hover emphasis, and processing highlights.
- **Danger / Coral**: `#ff7e92`
  Use for mute-danger states, destructive actions, and failure emphasis.
- **Primary Text**: `#ecf1f7`
  Main foreground text.
- **Muted Text**: `#8e99a7`
  Secondary text, hints, metadata, and low-priority labels.
- **Hairline / Border**: `#424f5e` at high transparency
  Use for subtle borders, dividers, and control outlines.

### Functional Roles

- **Primary action**: dark raised surface washed with cyan, never a flat bright cyan button
- **Selection**: cyan tint at low alpha over dark surfaces
- **Playback activity**: cyan or frost cyan, with light glow allowed
- **Monitoring / processing**: frost cyan before introducing any other semantic color
- **Danger / mute / failure**: coral, used sparingly and only when meaning is negative

### Color Behavior Rules

- Accent color is functional, not decorative.
- Large surfaces should remain dark and achromatic.
- Bright cyan should appear strongest around active controls, playheads, selected rows, and focused inputs.
- Avoid rainbow accents, purple gradients, or consumer-brand color variety.
- Avoid using pure white panels or light-mode surfaces inside the standalone app.

## 3. Typography Rules

### Font Family

- **Primary**: `Inter`
- **Fallback**: platform sans-serif when Inter is unavailable

This matches the current implementation and should stay aligned with the app code.

### Hierarchy

| Role | Font | Size | Weight | Notes |
|------|------|------|--------|-------|
| App Title | Inter | 34px | 700 | Main title in the top frame |
| Section Heading | Inter | 20px-24px | 700 | Use for major grouped areas when stronger emphasis is needed |
| Card Title | Inter | 15px-17px | 700 | Status cards, history rows, strong labels |
| Body | Inter | 14px-16px | 400 | Default reading and standard UI text |
| Control Label | Inter | 13px-15px | 400-700 | Buttons, control names, compact action text |
| Meta Label | Inter | 11px-12px | 400 | Hints, captions, waveform metadata, secondary guidance |

### Typography Principles

- Prefer weight contrast over dramatic size jumps.
- Use bold for titles and active emphasis; use regular for body and metadata.
- Keep labels compact and highly scannable.
- Maintain sentence case for most controls and messaging.
- Avoid oversized marketing headlines inside the app.
- Avoid Spotify-style all-caps control language unless a very small overline truly benefits from it.

### Voice In UI Copy

Text should sound like a practical studio tool:

- direct
- calm
- helpful
- slightly technical

Good examples:

- `Original track preview`
- `Separated stems will appear here after a successful run.`
- `Split To 6 Stems + Lead/Rhythm`

Avoid:

- hype language
- playful SaaS copy
- vague labels like `Continue`, `Magic`, or `Optimize`

## 4. Component Stylings

### Panels and Containers

- Large app regions should feel like machined dark modules.
- Standard outer radius: generous and soft, usually `20px-24px`.
- Recessed inner cards can tighten slightly to `14px-20px`.
- Use subtle black drop shadow plus faint inner highlight, matching the existing panel drawing style.
- Borders should be quiet and semi-transparent, never bright outlines.

### Buttons

#### Primary Action

- Base: dark raised surface with a cyan wash
- Text: primary text
- Radius: soft pill or rounded rectangle, depending on size
- State: slightly brighter on hover, slightly darker on press
- Accent glow: allowed at low opacity

Primary buttons should feel powered-on, not colorful.

#### Secondary Action

- Base: panel or panel-alt surface
- Text: primary or muted text depending on importance
- Border: hairline-level subtlety
- No ornamental gradients

#### Toggle / Selected Action

- Use the same dark base as secondary controls
- Add low-alpha cyan wash and focus-ring behavior when active

#### Danger Action

- Stay mostly dark
- Introduce coral through tint, outline, or text emphasis
- Never turn the whole interface red

### Tabs

- Tabs should read like compact studio navigation, not browser tabs
- Active tab: dark raised surface with cyan-tinted emphasis
- Inactive tabs: dark, low-contrast, text-muted
- Keep the top navigation calm and utility-like

### Inputs and Search

- Background: recessed dark surface
- Border: hairline
- Text: primary text
- Placeholder: muted text
- Focus: cyan ring or cyan-tinted outline, never a loud default blue browser feel

### Waveform Surfaces

Waveform is a hero element in this product. Treat it like the content spotlight.

- Waveform containers should be dark and slightly recessed
- Default waveform stroke should use cyan
- Active or monitored waveform states can lift toward frost cyan
- Loop regions can use low-alpha cyan fill
- Playhead can glow softly, but the glow should remain thin and precise
- Do not clutter waveform areas with unnecessary decorative chrome

### Stem Lanes

- Each lane should feel like a compact channel strip
- Selected lane: subtle cyan-tinted wash
- Non-selected lane: dark neutral with clear contrast against selected state
- Solo state: cyan-led active state
- Mute state: coral-led caution state
- Drag/export affordances should feel deliberate and tool-like, not playful

### History Rows

- Dense, readable, and understated
- Selected row should gain quiet cyan emphasis
- Metadata should remain highly legible in muted text
- Important state like processing or success can use frost cyan before introducing additional color

### Sliders and Knobs

- Volume and playback controls should feel hardware-inspired
- Track backgrounds remain dark and understated
- Active arc or fill uses cyan / frost cyan
- Knob labels remain small and crisp
- Avoid skeuomorphic texture, but keep a tactile impression through depth and glow

## 5. Layout Principles

### Product Layout Identity

The app is desktop-first and should preserve the feeling of a professional workstation.

The core mental model is:

- source and library context on one side
- waveform and stem state in the center
- actions, transport, and settings on the other side

This three-zone structure should remain easy to understand even as features expand.

### Spatial Rules

- Prioritize horizontal clarity before decorative layering
- Give waveform and stem views the most visual breathing room
- Keep transport and action clusters compact and aligned
- Use consistent vertical rhythm between labels, cards, and control groups
- Let dense areas breathe through spacing and luminance changes rather than large empty gaps

### Information Density

- Dense is good when the hierarchy is clear
- Avoid giant empty marketing spacing inside tool surfaces
- Avoid overly cramped controls that lose precision
- When in doubt, compress chrome before compressing waveform or track data

## 6. Depth and Elevation

Depth should feel engineered, not flashy.

- Primary depth cue: dark-on-dark surface contrast
- Secondary depth cue: subtle shadow under raised controls
- Tertiary depth cue: faint inner highlight or border
- Accent glow should be reserved for active signal states

Borrow from Raycast:

- quiet layered dark surfaces
- disciplined border use
- physical-feeling control depth

Borrow from Spotify:

- immersive audio-stage darkness
- rounded playback affordances
- content-first feeling around waveform and listening state

Do not borrow:

- Raycast red brand stripes
- Spotify green as the primary product accent
- bright consumer-grade gradients

## 7. Do's and Don'ts

### Do

- keep the near-black control-room baseline
- use cyan to guide attention to active state and signal flow
- let waveform, stem rows, and transport controls feel central
- keep panels rounded and tactile
- prefer subtle borders and low-alpha highlights
- make settings and history feel as polished as separation, not like placeholder admin screens

### Don't

- do not turn the UI into a clone of Raycast
- do not switch the brand accent to Spotify green
- do not introduce purple, magenta, or rainbow gradients as a shortcut for "modern"
- do not use white cards or bright backgrounds in the standalone app
- do not overuse glow; glow is a signal, not wallpaper
- do not make every selected state equally loud
- do not use generic dashboard cards that ignore the audio-tool identity

## 8. Responsive and Adaptive Behavior

This product is a desktop standalone app first, so the goal is adaptive resizing, not web-style mobile responsiveness.

### Behavior Rules

- Preserve the three-zone workstation feel for standard desktop widths
- When the window tightens, reduce chrome and secondary spacing before shrinking the waveform area too aggressively
- Keep transport controls stable and easy to hit
- Maintain readable metadata at smaller widths through truncation and hierarchy, not by removing critical state
- If sections must collapse in future iterations, collapse low-priority detail first

## 9. Agent Prompt Guide

### Quick Identity Summary

Use this when instructing an AI agent:

`Guitar Stem Split is a dark macOS audio workstation with near-black panels, cyan signal accents, Inter typography, rounded control surfaces, waveform-first hierarchy, and subtle engineered depth. It blends our current product look with a small amount of Raycast precision and Spotify-style audio immersion, but keeps its own cyan identity.`

### Priority Mix

When in doubt, follow this weighting:

- `70%` current Guitar Stem Split visual system
- `20%` Raycast desktop precision
- `10%` Spotify audio immersion

### Good Prompt Examples

- `Use DESIGN.md and redesign the Settings tab so it feels like the same workstation as the Separation tab. Keep the dark panel system, cyan focus states, and compact Inter typography.`
- `Build a History detail panel that matches Guitar Stem Split's studio-tool aesthetic. Make it dense, calm, and readable, with subtle cyan emphasis for selection and playback-related state.`
- `Refine the transport controls using the existing dark control-room theme. Keep them tactile and rounded, with cyan only on active or primary states.`

### Guardrail Prompt

If an agent starts drifting, restate this:

`Do not make this look like a SaaS dashboard, neon gaming UI, or Spotify clone. Preserve Guitar Stem Split's current dark audio-workstation identity and use cyan as the core signal color.`
