// TEST ONLY: the smallest product UI.
VIEWS.control = (main) => {
  const paintLinks = homeBar();
  const out = h('output', { class: 'big', 'aria-label': t('demo.speed') });
  main.append(h('section', { class: 'card hero' }, out));
  return {
    upd: () => {
      out.textContent = String((S.st && S.st.demo && S.st.demo.speed) || 0);
      paintLinks();
    },
  };
};

Object.assign(handlers, {
  demo: (d) => { if (S.st) { S.st.demo = d; clearOk(); } },
});

Object.assign(PRODUCT, {
  cmd: '/api/demo',
  value: (f) => S.st && S.st.demo && S.st.demo[f],
  trace: ['frames', 'mnt.dbg.frames'],
});

boot();
