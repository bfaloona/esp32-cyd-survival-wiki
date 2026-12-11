// Check of the GPS sharing code in the phone map page (firmware/src/mappage.h): after a location error on
// the phone, no old position is posted to the board, and the board's question about this phone stays
// readable. Not part of run.sh, because it needs Node.js.
// Run: node firmware/test/host/mappage_share_check.js firmware/src/mappage.h
const fs = require('fs');
const src = fs.readFileSync(process.argv[2], 'utf8');
const a = src.indexOf('var watchId=null'), b = src.indexOf("document.getElementById('share').onclick");
if (a < 0 || b < 0) { console.log('INCONCLUSIVE: block not found'); process.exit(2); }
const posts = []; let timers = [], ok = null, err = null, cleared = 0;
const btn = { className: '', innerHTML: '' };
const msg = { textContent: '', style: {} };
let reply = { ok: true };
const store = {};
const env = {
  document: { getElementById: () => btn }, location: { protocol: 'https:', hostname: 'x', search: '' },
  navigator: { geolocation: { watchPosition: (s, e) => { ok = s; err = e; return 7; }, clearWatch: () => { cleared++; } } },
  fetch: (u, o) => { posts.push(o.body); return Promise.resolve({ json: () => reply }); },
  msg, sessionStorage: { getItem: k => store[k] || null, setItem: (k, v) => { store[k] = v; } },
  setInterval: (f) => { timers.push(f); return timers.length; }, clearInterval: (id) => { timers[id - 1] = null; },
  setTimeout: () => 0, say: (t) => { msg.textContent = t; }, draw: () => {}, me: null, Date, Math,
};
const toggle = new Function(...Object.keys(env), src.slice(a, b) + '\nreturn toggleShare;')(...Object.values(env));
toggle();
const tick = () => timers.forEach(f => f && f());
ok({ coords: { latitude: 47.5, longitude: -122.3, accuracy: 8 } });
tick();
const before = posts.length;
err({ code: 3, message: 'Timeout expired' });           // the phone lost its GPS
tick(); tick(); tick();
const label = btn.innerHTML;
const afterErr = posts.length - before;
ok({ coords: { latitude: 47.6, longitude: -122.3, accuracy: 8 } });   // the fix is back
tick();
const resumed = posts.length - before - afterErr;
let fail = 0;
const check = (name, cond) => { console.log((cond ? 'PASS ' : 'FAIL ') + name); if (!cond) fail = 1; };
const settle = () => new Promise(r => setImmediate(r));
(async () => {
  await settle();
  check('a fix is posted, and posted again by the timer (control)', before >= 2);
  check('no old position is posted after a location error (posted ' + afterErr + ')', afterErr === 0);
  check('sharing resumes when the fix is back', resumed >= 1 && posts[posts.length - 1].indexOf('47.6') >= 0);
  check('the button does not say Sharing after the error (' + label + ')', label.indexOf('Sharing') < 0);
  check('the button says Sharing again after the new fix', btn.innerHTML.indexOf('Sharing') >= 0);
  // The board asks its user about this phone.
  reply = { ok: false, ask: '192.168.4.2', key: 777 };
  tick(); await settle();
  check('the page shows the address the board asks about', msg.textContent.indexOf('192.168.4.2') >= 0);
  check('the page shows the code of its key (777 gives 877): ' + msg.textContent, msg.textContent.indexOf('code 877') >= 0);
  check('the button does not say Sharing while the board asks (' + btn.innerHTML + ')', btn.innerHTML.indexOf('Sharing') < 0);
  reply = { ok: false, ask: '192.168.4.2', key: 0 };
  ok({ coords: { latitude: 47.6, longitude: -122.3, accuracy: 8 } });   // a position update must not wipe the message
  check('a position update leaves the message in place', msg.textContent.indexOf('192.168.4.2') >= 0);
  tick(); await settle();
  check('later posts carry the key the board gave', posts[posts.length - 1].indexOf('key=777') >= 0);
  reply = { ok: true };
  tick(); await settle();
  check('after Allow the button says Sharing and the message is gone', btn.innerHTML.indexOf('Sharing') >= 0 && msg.textContent === '');
  // A reply that arrives after the location error must not put "Sharing" back on the button.
  tick();                                                  // a post is on its way
  err({ code: 3, message: 'Timeout expired' });
  await settle();
  check('a late reply does not say Sharing after an error (' + btn.innerHTML + ')', btn.innerHTML.indexOf('Sharing') < 0);
  ok({ coords: { latitude: 47.6, longitude: -122.3, accuracy: 8 } });
  await settle();
  check('the button says Sharing after the next fix', btn.innerHTML.indexOf('Sharing') >= 0);
  // A reply that arrives after the user stopped sharing still holds the only copy of a new key.
  reply = { ok: false, ask: '192.168.4.2', key: 888 };
  tick();                                                  // a post is on its way
  toggle();                                                // the user stops sharing
  await settle();
  check('a key that arrives after Stop is kept', store.poskey === '888');
  process.exit(fail);
})();
