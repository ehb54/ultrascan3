# Desktop registration integration

The existing OpenSSL dependency verifies the signed file. No PHP or Sodium runtime is needed on desktop. A build without US3_REGISTRATION_KEYS retains the legacy UI. A release with registration enabled needs the approved public keys as a semicolon-separated list of id:base64 pairs. Never package an acceptance build. Preserve verification keys while supported files depend on them.

Run the website registration test first. Use its fixture directory and an isolated Qt application build configured with BUILD_TESTING=ON. Reconfigure after generating new fixtures. The CMake cache in this example is for testing only.

    cmake -S . -B "$build" -DBUILD_TESTING=ON -DUS3_REGISTRATION_KEYS="test:$(cat "$fixture/public")"
    cmake --build "$build" --target registration_acceptance registration_legacy us_license us us_2dsa
    QT_QPA_PLATFORM=offscreen "$build/bin/registration_acceptance" "$fixture"
    US3_SETTINGS_ROOT="$(mktemp -d)" "$build/bin/registration_legacy" "$fixture"

The acceptance runner creates a temporary settings root and captures start, review and registered screenshots. The legacy runner reads and writes settings at the supplied isolated location. Use the same temporary location across old and new library runs. Test installed packages separately on all supported platforms. Check offline import, a real browser round trip, keyboard access, reduced-color VNC and scaling before publishing.
