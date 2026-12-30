// port/ios/page.js -- for sign-in pages on iOS before 17 (page.m): menus made with popovertarget, which that Safari does not know. GitHub's own script for them is not even read there: it is written for Safari 16.4 and later.
(() => {
  const OPEN = ':popover-open', seen = e => e.getClientRects().length > 0;          // the class that GitHub's style asks for where the browser has no popovers
  const show = (e, on) => { e.classList.toggle(OPEN, on); e.style.cssText += on ? ';display:block!important;position:static!important;margin:8px 0!important;max-width:100%!important' : ';display:none!important'; };
  const fill = async f => { try { const r = await fetch(f.getAttribute('src'), {headers: {Accept: 'text/html', 'X-Requested-With': 'XMLHttpRequest'}}); if (r.ok) f.outerHTML = await r.text(); } catch (e) {} };
  addEventListener('click', e => {
    const b = e.target.closest && e.target.closest('button'); if (!b) return;
    const menu = document.getElementById(b.getAttribute('popovertarget') || ''), was = menu && seen(menu);
    setTimeout(() => {
      if (menu) { if (seen(menu) === was) { show(menu, !was); if (!was) menu.querySelectorAll('include-fragment[src]').forEach(fill); } return; }       // the page did it itself: nothing to do
      if (!location.pathname.startsWith('/sessions/two-factor') || !/more options/i.test(b.textContent) || document.getElementById('sm64ds-ways')) return;
      const l = document.createElement('div'); l.id = 'sm64ds-ways'; l.style.cssText = 'margin:8px 0;text-align:center';                                        // another kind of menu: what is in it
      for (const [name, at] of [['Text message (SMS)', 'sms/confirm'], ['Authenticator app', 'app'], ['Recovery code', 'recovery']]) {
        const a = document.createElement('a'); a.href = '/sessions/two-factor/' + at; a.textContent = name; a.style.cssText = 'display:block;padding:12px'; l.append(a);
      }
      b.after(l);
    }, 80);
  }, true);
  // GitHub's button to allow an app waits for the same script, a second, against clicks by mistake
  addEventListener('load', () => setTimeout(() => document.querySelectorAll('button[name=authorize][disabled], button.js-oauth-authorize-btn[disabled]').forEach(b => { b.disabled = false; }), 1500));
})();
