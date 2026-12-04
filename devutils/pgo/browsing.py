# Copyright 2026 The Helium Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""The sites of the browsing workload, and what is done on them."""

ACCEPT_CONSENT_JS = r"""
const label = /^\s*(accept|accept all|agree|i agree|allow all|got it|ok|alle akzeptieren|akzeptieren|tout accepter|aceptar todo)\s*$/i;
for (const b of document.querySelectorAll('button, [role=button]')) {
  if (label.test(b.innerText || '')) {
    b.click();
    break;
  }
}
"""


def get(url):
    """Opens url, and waits for it to load"""
    return {'action': 'get', 'url': url, 'ready_state': 'complete', 'timeout': '30s'}


def wait(duration):
    """Does nothing for a while"""
    return {'action': 'wait', 'duration': duration}


def run_js(script):
    """Runs script in the page"""
    return {'action': 'js', 'script': script}


def scroll(distance, duration, selector=None):
    """Scrolls the page, or the element of selector"""
    action = {'action': 'scroll', 'distance': distance, 'duration': duration}
    if selector:
        action['selector'] = selector

    return action


def type_text(text, duration):
    """Types text into the focused element"""
    return {'action': 'text_input', 'text': text, 'duration': duration}


SCROLL_THROUGH = [
    wait('1s'),
    run_js(ACCEPT_CONSENT_JS),
    scroll(2500, '3s'),
    wait('500ms'),
    scroll(2500, '3s'),
    scroll(-3000, '2s'),
    wait('1s'),
]

SEARCH_WIKIPEDIA = [
    run_js("document.querySelector('input[name=search]')?.focus()"),
    type_text('profile guided optimization', '1s'),
    # crossbench needs evemu on linux to press keys, and can't on macos or windows
    run_js("document.querySelector('input[name=search]')?.form.requestSubmit()"),
    wait('3s'),
    *SCROLL_THROUGH,
]

PLAY_VIDEO = [
    wait('2s'),
    run_js(ACCEPT_CONSENT_JS),
    run_js("const v = document.querySelector('video');"
           "if (v) { v.muted = true; v.play(); }"),
    wait('15s'),
    scroll(2000, '3s'),
    wait('2s'),
]

PAN_MAP = [
    wait('3s'),
    scroll(600, '2s', '#map'),
    wait('2s'),
]

SITES = {
    'wikipedia': ('https://en.wikipedia.org/wiki/Web_browser', SCROLL_THROUGH + SEARCH_WIKIPEDIA),
    'youtube': ('https://www.youtube.com/watch?v=aqz-KE-bpKQ', PLAY_VIDEO),
    'github': ('https://github.com/chromium/chromium/blob/main/base/values.cc', SCROLL_THROUGH),
    'lobsters': ('https://lobste.rs/', SCROLL_THROUGH),
    'bbc': ('https://www.bbc.com/news', SCROLL_THROUGH),
    'cnn': ('https://edition.cnn.com/', SCROLL_THROUGH),
    'guardian': ('https://www.theguardian.com/international', SCROLL_THROUGH),
    'nbcnews': ('https://www.nbcnews.com/', SCROLL_THROUGH),
    'amazon': ('https://www.amazon.com/s?k=laptop', SCROLL_THROUGH),
    'mdn': ('https://developer.mozilla.org/en-US/docs/Web/JavaScript/'
            'Reference/Global_Objects/Array', SCROLL_THROUGH),
    'usatoday': ('https://www.usatoday.com/', SCROLL_THROUGH),
    'discourse': ('https://meta.discourse.org/latest', SCROLL_THROUGH),
    'espn': ('https://www.espn.com/', SCROLL_THROUGH),
    'apple': ('https://www.apple.com/', SCROLL_THROUGH),
    'openstreetmap': ('https://www.openstreetmap.org/#map=12/48.8566/2.3522', PAN_MAP),
    'duckduckgo': ('https://duckduckgo.com/?q=web+browser+benchmark', SCROLL_THROUGH),
    'twitch': ('https://www.twitch.tv/directory', SCROLL_THROUGH),
    'python-docs': ('https://docs.python.org/3/library/stdtypes.html', SCROLL_THROUGH),
    'qq': ('https://news.qq.com/', SCROLL_THROUGH),
    'yahoo-japan': ('https://www.yahoo.co.jp/', SCROLL_THROUGH),
    'naver': ('https://www.naver.com/', SCROLL_THROUGH),
    'aljazeera': ('https://www.aljazeera.net/', SCROLL_THROUGH),
    'bbc-hindi': ('https://www.bbc.com/hindi', SCROLL_THROUGH),
    'yandex': ('https://yandex.ru/search/?text=браузер', SCROLL_THROUGH),
}


def page_config(only=None):
    """Returns the crossbench page config of the sites in only, or of all"""
    pages = {}
    for name, (url, actions) in SITES.items():
        if only is None or name in only:
            # crossbench swaps a page named like one of its own for that one
            pages[f'helium-{name}'] = [get(url), *actions]

    return {'pages': pages}
