# Desktop registration integration

The existing OpenSSL dependency verifies the signed file. No PHP or Sodium runtime is needed on desktop. A build without US3_REGISTRATION_KEYS retains the legacy UI. A release with registration enabled needs the approved public keys as a semicolon-separated list of id:base64 pairs. Never package an acceptance build. Preserve verification keys while supported files depend on them.

Run the website registration test first. Use its fixture directory and an isolated Qt application build configured with BUILD_TESTING=ON. Reconfigure after generating new fixtures. The CMake cache in this example is for testing only.

    cmake -S . -B "$build" -DBUILD_TESTING=ON -DUS3_REGISTRATION_KEYS="test:$(cat "$fixture/public")"
    cmake --build "$build" --target registration_acceptance registration_legacy us_license us us_2dsa
    QT_QPA_PLATFORM=offscreen "$build/bin/registration_acceptance" "$fixture"
    US3_SETTINGS_ROOT="$(mktemp -d)" "$build/bin/registration_legacy" "$fixture"

The acceptance runner creates a temporary settings root and captures start, review and registered screenshots. The legacy runner reads and writes settings at the supplied isolated location. Use the same temporary location across old and new library runs. Test installed packages separately on all supported platforms. Check offline import, a real browser round trip, keyboard access, reduced-color VNC and scaling before publishing.

## Build against a preview website

A preview desktop and its website must agree on three things: the HTTPS origin, the issuer and the verification key. Choose them when configuring the build. A program cannot change them while it runs.

| Setting | Default | Use |
| --- | --- | --- |
| `US3_REGISTRATION_ORIGIN` | `https://ultrascan.aucsolutions.com` | Website for browser, device and legacy registration |
| `US3_REGISTRATION_ISSUER` | `https://ultrascan.aucsolutions.com` | Issuer that a signed registration must name. CMake requires it to equal the origin |
| `US3_REGISTRATION_KEYS` | none | Public keys, as described above |
| `US3_NOTICES_URL` | `https://ultrascan.aucsolutions.com/notices.json` | Notices shown by the main window. Independent of registration |

    cmake -S . -B "$build" -DUS3_PROFILE=APP -DUS3_BUILD_SOMO=OFF \
      -DUS3_REGISTRATION_ORIGIN=https://localhost:18443 \
      -DUS3_REGISTRATION_ISSUER=https://localhost:18443 \
      -DUS3_NOTICES_URL=https://localhost:18443/notices.json \
      -DUS3_REGISTRATION_KEYS="preview:$PUBLIC_KEY"

The computer must trust the preview website's certificate. Links to public pages, such as help and downloads, still open the real website. Do not package or share a preview build. Use a new build folder for a release, because CMake remembers these settings.

The tests `test_us_registration_network` and `test_us_launcher_addresses` need no website. They catch requests with a local proxy, which Qt does not use for `localhost`. To run them with preview settings, use a separate `US3_PROFILE=TEST` build and a host name such as `https://preview.example.invalid:18443`. With `localhost` their network checks are skipped.

These settings replace the temporary source overlay in the uslims_stack preview tool, `scripts/review-preview/README.md`. The overlay edited the registration address in `gui/us_registration_dialog.cpp` and `gui/us_license.cpp`, the issuer in `utils/us_registration.cpp` and both notice addresses in `programs/us/us.cpp`. Those files no longer contain the addresses, so the overlay step stops with an error on this revision. Pass the settings to CMake instead.
