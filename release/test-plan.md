# Test plan: PowerMesh

## Fixtures

A fake MeshCore radio on the host: `make fixture`, then
`build/fixture 5000 dist/$V/evidence/{p}-fixture.log &`. It listens on every
interface, knows two contacts (alice, repeater1) and logs `CONNECTED`, one
`CMD <code>` line per command (APP_START is `CMD 1`) and
`SEND_TXT_MSG text=<text>` for each message sent. Use a fresh log per platform.

Address the app connects to: `$HOSTIP:5000` from VMs
(`ip route get 1.1.1.1 | grep -oP 'src \K\S+'`), `127.0.0.1:5000` under Xvfb.
Stop it afterwards with `pkill -x fixture`.

## Fresh state

- Renku OS: `rm -rf ~/config/settings/PowerMesh ~/config/settings/Meshy`
- VitruvianOS: `rm -rf ~/.local/share/powermesh`
- Linux (xtest.sh's HOME_DIR): `rm -rf $HOME_DIR/.local/share/powermesh`

## Feature checks

### connect
Steps: in the main window's "Connection" tab, open the "Connect over:" menu
and choose "TCP (Wi-Fi)". Click into the "Address:" field, select all, type
the fixture address, click "Connect". Wait 5 s, then open the "Contacts" tab
and take a screenshot.
PASS when: the fixture log has `CONNECTED` and `CMD 1`, and OCR of the
Contacts screenshot shows "alice".

### send
Steps: in "Contacts", click "alice", click "Open". Click into the message
field at the bottom of the chat, type "hello from {p}", click "Send". Wait
3 s, take a screenshot.
PASS when: the fixture log has `SEND_TXT_MSG text=hello from {p}`, and OCR of
the chat shows "hello from {p}".
