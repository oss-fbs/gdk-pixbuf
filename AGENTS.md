# AGENTS.md — gdk-pixbuf C library fork

**Developer only.** This file and `PLAN.md` are for developers working in this checkout.

- Do not mention them in `README`, `NEWS`, `INSTALL`, HTML, man pages, or other user-facing files.
- Do not include them in distribution tarballs or upload them to GitHub.

Goal: maintain a C library that provides the existing gdk-pixbuf C API and ABI while using the in-tree C loaders. No Rust is required.

The public name, soname, and pkg-config module stay those of gdk-pixbuf for ABI compatibility.

## Language & dependency rules

- C only.
- No Rust is required at build or runtime.
- Prefer the existing in-tree C loaders. External loaders must not require Rust.
- Never install the built libraries into the live system prefix. Use a staging prefix or DESTDIR only.
- Prefer plain wording: **C library**. Do not use “pure C” in this file or in public documents.

## Untrusted input

Treat image files and data buffers as untrusted. Soft-fail with `GError` where the API supports it. Do not abort or assert on attacker-controlled bytes.

- Check lengths, counts, and dimensions before allocate or copy.
- Use checked size math. Reject overflow.
- Prefer fail-with-error over unbounded allocation.
- Do not add a decoder without a bound.

## Copyright notices

- Every new file, and every file this project updates, gets `Copyright (C) 2026 Randy Butler`.
- Keep existing copyright lines. Add; do not replace.
- After the copyright line(s), include the appropriate license notice for the file.

This is a developer rule. Do not copy it into `README` or `NEWS`.

## Privacy & public packaging

- Public name: **Randy Butler** only.
- Public contact: **oss@familybusinesssoftware.com** only.
- No private paths in public docs or packaging.
- `AGENTS.md` and `PLAN.md` stay developer-only: not in README/NEWS/INSTALL, not in distribution tarballs, not uploaded to GitHub.
- `.gitattributes` marks both `export-ignore`. `git archive` omits them.

## Build rules

- All installation must go to a private prefix or DESTDIR. Do not install into `/usr` or the live system.
- Keep the public name, soname, and pkg-config module of gdk-pixbuf for ABI compatibility.
- Build with `make`. `make test` runs the C tests. `make asan` and `make asan-test` are the sanitizer build in `build-asan/`. `make fuzz` needs clang and writes `build-fuzz/`. `make install` stages into `./prefix` and refuses `/`, `/usr`, and `/usr/local`.

## Documentation

- `NEWS` records only user- and packager-visible changes.
- Do not put internal build policy in `NEWS`.
- User-facing files describe the library as a C library that provides the gdk-pixbuf API and the same practical functionality as the current version, with no Rust required.
- Do not mention `PLAN.md` or other internal files in `README` or `NEWS`.

## Current snapshot

- This tree is a C library fork of gdk-pixbuf 2.44.8.
- In-tree C loaders are enabled.
- SVG loading uses the C oss-fbs librsvg.
- See the internal roadmap notes for remaining differences from a glycin-enabled build. Those differences are left as they are unless a task says otherwise.

## Further reading

- `README` — what this tree is (C library, same practical functionality, no Rust required).
- `NEWS` — user-visible changelog.
- Internal: `PLAN.md` (roadmap and remaining differences).
