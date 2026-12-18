"""Static checks on the SPA sources: security rules, string and icon use."""
import re
import unittest

from webtest_common import all_strings, build_web, core_table, Sources

S = Sources()
APP, CSS, HTML, ICONS = S.app, S.css, S.html, S.icons
EN = all_strings()

NOT_KEYS = {"e4m.msg", "product.js"}
DOTTED = re.compile(r"""['"]([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)+)['"]""")
PREFIX = re.compile(r"""['"]([a-z][a-z0-9_]*(?:\.[a-z0-9_]+)*\.)['"]""")


def icon_ids():
    return set(re.findall(r'id="i-([a-z0-9-]+)"', ICONS))


def used_icons():
    """Every string literal that names an icon counts as a use."""
    return icon_ids() & set(re.findall(r"'([a-z0-9-]+)'", APP))


def named_icons():
    pats = [r"\bic\('([a-z0-9-]+)'", r"\bbtn\('([a-z0-9-]+)'", r"\bic: '([a-z0-9-]+)'",
            r"\bicon: '([a-z0-9-]+)'", r"\bchip\('([a-z0-9-]+)'",
            r"\bnumDef\('[a-z_]+',\s*'([a-z0-9-]+)'"]
    return {m for p in pats for m in re.findall(p, APP)}


class Stream(unittest.TestCase):
    def test_handlers_cover_every_event_every_firmware_sends(self):
        # `reboot` is the last frame before a planned restart and shows the
        # reconnect overlay.
        block = re.search(r"const handlers = \{(.*?)\n\};", S.core, re.S).group(1)
        names = set(re.findall(r"^  ([a-z]+):", block, re.M))
        self.assertEqual(names, {"state", "net", "cmd", "ota", "log", "ping", "reboot"})
        reboot = re.search(r"^  reboot: \(\) => \{(.*?)^  \},", block, re.S | re.M).group(1)
        self.assertIn("reconnect('mnt.rebooting'", reboot)


class Security(unittest.TestCase):
    def test_no_html_sinks(self):
        bad = re.compile(r"innerHTML|outerHTML|insertAdjacentHTML|document\.write|\beval\s*\(|new Function|javascript:")
        for f in S.files:
            if f.suffix == ".js":
                self.assertIsNone(bad.search(f.read_text(encoding="utf-8")), f.name)

    def test_no_inline_handlers_or_styles_in_markup(self):
        self.assertIsNone(re.search(r"\son[a-z]+=", HTML))
        self.assertNotIn("style=", HTML)
        self.assertNotIn("<script>", HTML)
        self.assertNotIn("setAttribute('style'", APP)
        self.assertNotIn("cssText", APP)

    def test_no_external_resources(self):
        allowed = {"http://www.w3.org/2000/svg"}
        for f in S.files:
            text = f.read_text(encoding="utf-8")
            for url in re.findall(r"https?://[^\s\"')]+", text):
                self.assertIn(url, allowed, f"{f.name}: {url}")
        self.assertNotIn("@import", CSS)
        self.assertNotIn("url(", CSS)

    def test_every_write_goes_through_the_api_helper(self):
        # fetch only inside api(); XHR only for the OTA upload.
        self.assertEqual(len(re.findall(r"\bfetch\(", APP)), 1)
        self.assertEqual(len(re.findall(r"new XMLHttpRequest", APP)), 1)
        self.assertIn("X-E4M", APP)
        self.assertEqual(APP.count("'X-E4M'"), 1 + 1)  # api() and upload()
        self.assertIn("application/octet-stream", APP)

    def test_password_inputs_are_never_prefilled(self):
        self.assertNotRegex(APP, r"type:\s*'password'[^}]*\bvalue:")
        self.assertIn("autocomplete: d.ty === 'secret' ? 'new-password'", APP)

    def test_logical_css_properties_only(self):
        css = CSS
        physical = re.compile(r"(?<![-\w])(margin|padding)-(left|right|top|bottom)\s*:"
                              r"|(?<![-\w])(left|right|top|bottom)\s*:"
                              r"|(?<![-\w])(width|height|min-width|max-width|min-height|max-height)\s*:")
        self.assertEqual([m.group(0) for m in physical.finditer(css)], [])
        self.assertNotIn("text-align: left", css)
        self.assertNotIn("text-align: right", css)

    def test_color_scheme_and_mobile_first(self):
        css = CSS
        self.assertIn("prefers-color-scheme: dark", css)
        self.assertIn("prefers-reduced-motion", css)
        self.assertNotIn("max-width", css)
        self.assertIn("viewport", HTML)

    def test_the_ca_certificate_is_write_only(self):
        field = re.search(r"^const mkCa = .*?^};", S.core, re.S | re.M).group(0)
        self.assertIn("{ pem }", field)
        self.assertNotRegex(field, r"\br\.pem\b")

    def test_the_ca_field_looks_like_the_other_rows(self):
        field = re.search(r"^const mkCa = .*?^};", S.core, re.S | re.M).group(0)
        self.assertIn("class: 'tag', text: t('set.isset')", field)
        self.assertNotIn("class: 'live'", field)
        # a product may centre its own hints; this one stays with its field
        self.assertIn(".ca > .hint { text-align: start; }", CSS)

    def test_the_ca_certificate_follows_the_tls_switch_and_the_one_save(self):
        defs = re.search(r"^  mqtt: \[(.*?)^  \],", S.core, re.S | re.M).group(1)
        # port, TLS (which moves the port), its certificate, then the login
        self.assertRegex(defs, r"numDef\('port'[^\n]*\n\s*\{\s*k: 'tls'(?s:.*?)\},\s*"
                               r"\{ k: 'ca', ty: 'ca'[^\n]*show: \(g\) => g\('tls'\) \},"
                               r"\s*\{ k: 'user'")
        field = re.search(r"^const mkCa = .*?^};", S.core, re.S | re.M).group(0)
        self.assertIn("if (row.hidden) return undefined;", field)
        self.assertNotIn("primary", field)  # no Save of its own
        self.assertRegex(S.core, r"for \(const send of first\) await send\(\);"
                                 r"\s*if \(changed\) fill\(await api\('PUT'")


class StateDrivenUi(unittest.TestCase):
    def test_unit_config_is_fetched_only_by_its_own_form(self):
        gets = re.findall(r"api\('GET',\s*'/api/config/[a-z]", APP)
        self.assertEqual(len(gets), 1)  # the CA certificate; a form builds its path
        self.assertIn("'/api/config/' + group", APP)

    def test_setup_hides_the_admin_password_once_one_exists(self):
        self.assertIn("S.hello.admin_set", APP)

    def test_the_event_stream_follows_tab_visibility_and_uploads(self):
        self.assertEqual(APP.count("new EventSource("), 1)
        self.assertIn("U.liveLink(", APP)
        self.assertIn("awake: () => !D.hidden || S.uploading", APP)
        self.assertIn("D.addEventListener('visibilitychange', () => live.refresh());", APP)
        self.assertRegex(APP, r"S\.uploading = true;(?s:.*?)await upload\((?s:.*?)"
                              r"finally \{\s*S\.uploading = false;\s*live\.refresh\(\);")
        self.assertNotIn("esRetry", APP)

    def test_a_command_result_lost_with_the_stream_is_no_timeout(self):
        self.assertIn("S.drops += 1;", APP)
        self.assertIn("if (S.drops === drops) fail(field, p, 'timeout');", APP)

    def test_scan_polling_ends_with_its_view(self):
        self.assertIn("U.scanPoll(", APP)
        self.assertIsNone(re.search(r"setTimeout\(\(\) => scan\(", APP))
        for view in ("wifi", "setup"):
            body = re.search(r"^VIEWS\.%s = .*?^\};" % view, APP, re.S | re.M).group(0)
            self.assertRegex(body, r"off: (\w+ && )?sb\.stop", view)
        setup = re.search(r"^VIEWS\.setup = .*?^\};", APP, re.S | re.M).group(0)
        self.assertRegex(setup, r"const finish = \(name\) => \{\s*sb\.stop\(\);")

    def test_one_reload_wait_and_safe_hash_lookup(self):
        self.assertIn("const reconnect = U.rebootWait(", APP)
        self.assertIn("U.viewOf(location.hash, PRODUCT.routes)", APP)
        self.assertNotIn("PATHS", APP)

    def test_password_inputs_carry_password_manager_hints(self):
        # security.md "Secrets": deliberate, the user name is a hidden field.
        self.assertEqual(set(re.findall(r"autocomplete: '(current-password|new-password)'", APP)),
                         {"current-password", "new-password"})
        self.assertRegex(APP, r"name: 'username', value: 'admin', autocomplete: 'username', readonly: true")

    def test_unclaimed_and_closed_shows_the_hold_notice(self):
        self.assertIn("S.mode = U.entryView(S.hello);", APP)
        view = re.search(r"^VIEWS\.hold = .*?^\};", APP, re.S | re.M).group(0)
        for need in ("t('setup.hold')", "t('setup.then')", "U.watchHold(", "'/api/hello'", "off:"):
            self.assertIn(need, view)
        for banned in ("input", "/api/login", "form"):
            self.assertNotIn(banned, view)
        self.assertLessEqual(max(len(EN["setup.hold"]), len(EN["setup.then"])), 24)

    def test_the_product_fills_in_its_part_and_boots(self):
        self.assertEqual(S.product.count("Object.assign(PRODUCT, {"), 1)
        self.assertTrue(S.product.rstrip().endswith("boot();"))
        self.assertRegex(S.product, r"(?m)^VIEWS\.control = ")
        self.assertNotIn("\nboot();", S.core)


class Strings(unittest.TestCase):
    def test_every_literal_key_exists(self):
        keys = {k for k in DOTTED.findall(APP) if k not in NOT_KEYS}
        self.assertEqual(sorted(k for k in keys if k not in EN), [])

    def test_every_key_is_used(self):
        literals = set(DOTTED.findall(APP)) | set(re.findall(r"\{\{t:([a-z0-9_.]+)\}\}", HTML))
        prefixes = set(PREFIX.findall(APP))
        unused = sorted(k for k in EN if k not in literals and not any(k.startswith(p) for p in prefixes))
        self.assertEqual(unused, [])

    def test_dynamic_prefixes_have_entries(self):
        for p in set(PREFIX.findall(APP)) - {"e4m."}:
            self.assertTrue(any(k.startswith(p) for k in EN), p)

    def test_template_keys_exist(self):
        for k in re.findall(r"\{\{t:([a-z0-9_.]+)\}\}", HTML):
            self.assertIn(k, EN)

    def test_all_rest_and_command_error_codes_have_text(self):
        codes = ["json", "invalid", "range", "length", "format", "cross", "auth", "csrf", "forbidden",
                 "not_found", "method", "busy", "link", "too_large", "locked", "internal", "not_ready",
                 "image", "timeout", "mismatch", "failed", "net", "unknown"]
        for c in codes:
            self.assertIn("err." + c, EN, c)

    def test_product_strings_do_not_repeat_the_core(self):
        from webtest_common import en_table
        own = {k: v for k, v in en_table().items() if not k.startswith("_")}
        same = sorted(k for k, v in own.items() if core_table().get(k) == v)
        self.assertEqual(same, [])

    def test_settings_forms_cover_every_field(self):
        fields = {
            "net": ["hostname", "ssid", "psk", "ntp_server", "tz_offset_min", "tz_dst", "public_state", "clock_12h"],
            "mqtt": ["host", "port", "tls", "user", "password", "base_topic", "discovery", "discovery_prefix"],
        }
        for group, names in fields.items():
            for n in names:
                self.assertRegex(S.core, r"\bk: '%s'|numDef\('%s'" % (n, n), f"{group}.{n}")
        self.assertIn("numDef('port', 'plug', 'set.mqtt.port', 1, 65535", S.core)

    def test_sensor_sections_are_tabs_with_keyboard_and_error_handling(self):
        for part in ("role: 'tablist'", "role: 'tab'", "role: 'tabpanel'", "'aria-controls'",
                     "'aria-labelledby'", "U.tabKey(", "x.button.tabIndex = on ? 0 : -1",
                     "x.panel.hidden = !on", "tabset.pick(x.tab.i)"):
            self.assertIn(part, APP)
        self.assertNotIn("class: 'sec'", APP)
        css = CSS
        for sel in (".tabs {", ".tab {", ".tab[aria-selected=true]", ".tab[data-bad]", ".tab:focus-visible"):
            self.assertIn(sel, css)

    def test_device_form_has_the_open_state_switch_and_its_warning(self):
        block = re.search(r"^  device: \[(.*?)^  \],", APP, re.S | re.M).group(1)
        self.assertIn("{ k: 'public_state', ty: 'bool', ic: 'lock', l: 'set.net.public_state' }", block)
        self.assertIn("ty: 'note', ic: 'warning', text: 'set.net.public_state_note', show: (g) => g('public_state')", block)
        self.assertGreater(block.index("public_state_note"), block.index("k: 'public_state'"))
        en = core_table()
        self.assertIn("set.net.public_state", en)
        self.assertGreaterEqual(en["_limits"]["set.net.public_state_note"], len(en["set.net.public_state_note"]))

    def test_device_form_offers_12_and_24_hour_time(self):
        block = re.search(r"^  device: \[(.*?)^  \],", APP, re.S | re.M).group(1)
        self.assertIn("{ k: 'clock_12h', ty: 'seg', ic: 'clock', l: 'set.net.clock_12h', "
                      "opts: [[true, '12h'], [false, '24h']] }", block)
        self.assertIn("set.net.clock_12h", EN)

    def test_every_page_below_home_has_a_home_button_in_the_corner(self):
        bar = re.search(r"^const setBar = .*?^};", APP, re.S | re.M).group(0)
        self.assertIn("const below = back !== null;", bar)
        last = re.findall(r"^  (.*bar\.append\(.*)$", bar, re.M)[-1]
        self.assertTrue(last.startswith("if (below) bar.append(btn('home', t('nav.home'), () => go('')"), last)
        # setup and its pages pass a way back; only the pages before login pass null
        calls = re.findall(r"^\s*setBar\(([^,]+), ([^)]+)\);", APP, re.M)
        self.assertEqual({k for k, back in calls if back == "null"}, {"'login.title'", "'setup.title'"})
        self.assertEqual({back for _, back in calls} - {"null"}, {"''", "'set'"})

    def test_sign_out_sits_on_the_home_screen_not_in_setup(self):
        bar = re.search(r"^const homeBar = .*?^};", S.core, re.S | re.M).group(0)
        # settings keeps the corner that holds "home" on the other pages
        self.assertLess(bar.index("btn('logout'"), bar.index("btn('settings'"))
        self.assertNotIn("logout", re.search(r"^VIEWS\.menu = .*?^};", S.core, re.S | re.M).group(0))
        self.assertIn("homeBar(", S.product)

    def test_text_inputs_and_dropdowns_share_one_height(self):
        css = CSS
        rule = re.search(r"^((?:input\[type=\w+\], )+select) \{(.*?)\}", css, re.S | re.M)
        self.assertIsNotNone(rule)
        for kind in ("text", "password", "number"):
            self.assertIn(f"input[type={kind}]", rule.group(1))
        self.assertIn("block-size: var(--tap)", rule.group(2))
        # Safari ignores the height of a native select
        self.assertRegex(css, r"select \{\s*appearance: none;")

    def test_the_clock_sits_below_every_page_outside_the_views(self):
        boot = re.search(r"^const boot = .*?^};", APP, re.S | re.M).group(0)
        self.assertLess(boot.index("id: 'main'"), boot.index("id: 'now'"))
        self.assertIn("setInterval(paintClock, 1000)", boot)
        self.assertEqual(APP.count("class: 'now'"), 1)
        # repainted on every view change and state update, only when signed in
        for name in ("upd", "render"):
            self.assertIn("paintClock();", re.search(rf"^const {name} = .*?^}};", APP, re.S | re.M).group(0))
        self.assertIn("S.mode === 'ready'", re.search(r"^const paintClock = .*?^};", APP, re.S | re.M).group(0))

    def test_the_firmware_version_ends_the_clock_line(self):
        boot = re.search(r"^const boot = .*?^};", APP, re.S | re.M).group(0)
        self.assertLess(boot.index("class: 'when'"), boot.index("class: 'ver'"))
        paint = re.search(r"^const paintClock = .*?^};", APP, re.S | re.M).group(0)
        self.assertIn("put(ver, sys.fw ? 'v' + sys.fw : '');", paint)
        # shown before the device has the time: only the left part hides then
        self.assertLess(paint.index("put(ver,"), paint.index("when.hidden = !known;"))
        self.assertIn(".ver { margin-inline-start: auto; }", CSS)

    def test_en_values_have_no_trailing_space(self):
        for k, v in EN.items():
            self.assertEqual(v, v.strip(), k)


class Icons(unittest.TestCase):
    def test_every_used_icon_exists(self):
        self.assertEqual(sorted(named_icons() - icon_ids()), [])

    def test_every_icon_is_used(self):
        self.assertEqual(sorted(icon_ids() - used_icons()), [])

    def test_symbols_are_well_formed(self):
        self.assertEqual(len(re.findall(r'viewBox="0 0 24 24"', ICONS)), len(icon_ids()))
        self.assertEqual(len(re.findall(r"<symbol ", ICONS)), len(re.findall(r"</symbol>", ICONS)))
        self.assertEqual(len(icon_ids()), len(re.findall(r"<symbol ", ICONS)))
        for d in re.findall(r'\bd="([^"]*)"', ICONS):
            self.assertRegex(d, r"^[MmLlHhVvCcSsQqTtAaZz0-9eE.,\s-]+$")


class Bundle(unittest.TestCase):
    def test_build_contains_every_source_file(self):
        res = build_web.build("en")
        js = next(a for a in res.assets if a.path.endswith(".js")).raw.decode()
        for sym in ("E4MUtil", "EventSource", "/api/events", "PRODUCT"):
            self.assertIn(sym, js)
        self.assertNotIn("innerHTML", js)
        self.assertLess(js.index("const E4MUtil"), js.index("const PRODUCT"))


if __name__ == "__main__":
    unittest.main()
