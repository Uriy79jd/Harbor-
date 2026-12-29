// What someone types into the address bar, and how an address is shown.

export class Engine {
  name: string;
  query: string;

  constructor(name: string, query: string) {
    this.name = name;
    this.query = query;
  }
}

export const ENGINES: Engine[] = [
  new Engine('Google', 'https://www.google.com/search?q='),
  new Engine('DuckDuckGo', 'https://duckduckgo.com/?q='),
  new Engine('Bing', 'https://www.bing.com/search?q='),
  new Engine('Ecosia', 'https://www.ecosia.org/search?q='),
  new Engine('Startpage', 'https://www.startpage.com/sp/search?query=')
];

const NUMBERS = /^\d{1,3}(\.\d{1,3}){3}(:\d+)?([\/?#].*)?$/;
const LOCAL = /^(localhost|[a-z0-9-]+\.local)(:\d+)?([\/?#].*)?$/i;
const HOST = /^([^\s\/?#@:.]+\.)+([a-z]{2,}|xn--[a-z0-9-]+|[^\x00-\x7F]{2,})\.?(:\d+)?([\/?#].*)?$/i;

/** An address for what was typed: itself, with https:// before it, or a search for it. */
export function addressFor(typed: string, engine: number): string {
  const text = typed.trim();
  if (/^(https?|file):\/\/\S+$/i.test(text) || /^about:blank$/i.test(text)) {
    return text;
  }
  if (NUMBERS.test(text) || LOCAL.test(text)) {
    return 'http://' + text;
  }
  if (HOST.test(text)) {
    return 'https://' + text;
  }
  const chosen = ENGINES[engine] ?? ENGINES[0];
  return chosen.query + encodeURIComponent(text);
}

/** The site of an address without "www.", as the bar shows it. */
export function siteOf(address: string): string {
  const found = /^[a-z]+:\/\/(?:[^\/?#]*@)?([^\/?#]*)/i.exec(address);
  if (!found) {
    return address;
  }
  return found[1].replace(/^www\./i, '').replace(/:(80|443)$/, '');
}

/** An address without what nobody reads: https://, www. and the last slash. */
export function shortAddress(address: string): string {
  return address.replace(/^https?:\/\/(www\.)?/i, '').replace(/\/$/, '');
}

/** What was searched for, if the address is a search of one of the engines, otherwise nothing. */
export function searchIn(address: string): string {
  for (const engine of ENGINES) {
    if (address.startsWith(engine.query)) {
      const words = address.substring(engine.query.length).split(/[&#]/)[0].replace(/\+/g, ' ');
      try {
        return decodeURIComponent(words);
      } catch (e) {
        return words;
      }
    }
  }
  const google = /^https:\/\/www\.google\.[a-z.]+\/search\?(?:.*&)?q=([^&#]*)/.exec(address);
  if (google) {
    try {
      return decodeURIComponent(google[1].replace(/\+/g, ' '));
    } catch (e) {
      return google[1];
    }
  }
  return '';
}

/** Can two addresses be taken for the same page? */
export function samePage(a: string, b: string): boolean {
  return shortAddress(a.split('#')[0]) === shortAddress(b.split('#')[0]);
}

/** A name for a file that no folder trips over. */
export function fileName(wanted: string): string {
  const name = wanted.replace(/[\/\\:*?"<>|\x00-\x1F]/g, '_').replace(/^\.+/, '').trim();
  return name.length > 120 ? name.substring(name.length - 120) : (name || 'download');
}
