#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Print the HTTP header a Loxone Miniserver needs to send commands to the bridge.

Loxone's virtual outputs only send Basic authentication, and the bridge's page only takes
Digest. ESPHome checks a Digest answer without keeping track of the nonce it gave out
(web_server_idf: "stateless ... does not defend against replay"), so an answer computed once
is accepted until the page's password changes. See docs/loxone.md.

  tools/loxone_header.py [--user admin] [--check http://192.0.2.20] [| pbcopy]

Asks for the page's password and never prints it. The header it prints is refused on GET,
but it opens every POST of the page: lamp commands, pairing, the MQTT and Wi-Fi settings,
and a new page password, which also opens the updates over Wi-Fi. Keep it as private as the
password. A new page password revokes it.
--check sends the bridge a POST /api/set with no setting: 400 means the header was accepted,
and the lamp doesn't move.
"""
import argparse
import getpass
import hashlib
import secrets
import sys
import urllib.error
import urllib.request

REALM = "Login Required"  # ESPHome's realm
URI = "/api/set"
METHOD = "POST"
NC = "00000001"


def md5(text):
    return hashlib.md5(text.encode()).hexdigest()


def authorization(user, password, nonce, cnonce):
    """The Authorization header's value, RFC 2617 with qop=auth, as ESPHome checks it."""
    ha1 = md5(f"{user}:{REALM}:{password}")
    ha2 = md5(f"{METHOD}:{URI}")
    response = md5(f"{ha1}:{nonce}:{NC}:{cnonce}:auth:{ha2}")
    return (f'Digest username="{user}", realm="{REALM}", nonce="{nonce}", uri="{URI}", '
            f'qop=auth, nc={NC}, cnonce="{cnonce}", response="{response}"')


def loxone_field(auth):
    """What goes in the virtual output command's HTTP header field: both headers on one line,
    joined by a literal backslash-r-backslash-n, which Loxone turns into a line break."""
    return "Content-Type: application/x-www-form-urlencoded\\r\\nAuthorization: " + auth


def check(base, auth):
    """POST /api/set with no setting. Returns the HTTP status."""
    request = urllib.request.Request(
        base.rstrip("/") + URI, data=b"", method=METHOD,
        headers={"Content-Type": "application/x-www-form-urlencoded", "Authorization": auth})
    try:
        with urllib.request.urlopen(request, timeout=10) as reply:
            return reply.status
    except urllib.error.HTTPError as e:
        return e.code


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--user", default="admin", help="the page's user name (default: admin)")
    parser.add_argument("--check", metavar="URL", help="the bridge's address, e.g. http://192.0.2.20")
    args = parser.parse_args()
    password = getpass.getpass("The bridge page's password: ")
    if not password:
        sys.exit("No password given")
    auth = authorization(args.user, password, secrets.token_hex(16), secrets.token_hex(8))
    if args.check:
        status = check(args.check, auth)
        verdict = {400: "accepted",
                   401: "refused: wrong user name or password",
                   403: "refused: the page's default password is still in use; change it first"}
        print(f"{args.check}: HTTP {status}, {verdict.get(status, 'unexpected')}", file=sys.stderr)
        if status != 400:
            sys.exit(1)
    # No line break at the end when piped (to pbcopy, say): pasted into Loxone, it would end
    # the header early and push the body down a line.
    sys.stdout.write(loxone_field(auth) + ("\n" if sys.stdout.isatty() else ""))


if __name__ == "__main__":
    main()
