# First Light chapter mode on macOS

The optional launch path is selected with `--first-light` before the default run loop starts. It runs the shared chapter in the same process on the main thread. The host owns the selected resident and world, including the existing slot lock. It does not attach to a second running process or read its most recent save. Quit one owner before opening another.

Configure the sibling After Dawn project with FIRST_LIGHT_HOSTS=ON and FIRST_LIGHT_VIEWER pointing at this Viewer checkout. Build first_light and living-first-light. The latter is an opt-in co-build of the C++ Living World renderer against the chapter engine. Its normal locked adapter remains a separate build. For the full macOS viewer, pass the absolute dylib path as FINALVERSE_FIRST_LIGHT_LIBRARY and include its directory in the executable runtime search path.

The Viewer X build script accepts the same path through its environment. Build it with full Xcode and its existing media, renderer, catalog and pack inputs. Start the resulting executable from the directory containing the private chapter assets. Use the same Mac SDK as the chapter library. Private chapter mode requires a compatible Mac regardless of the older base Viewer deployment target.

This mode enters After Dawn directly and exits when the chapter closes. There is no hot handoff from an already open SwiftUI catalog, no new identity store and no automatic permission to change the world. Both normal Viewer launch paths remain the default.
