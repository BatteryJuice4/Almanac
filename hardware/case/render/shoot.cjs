// node shoot.cjs '[["name","view=front",700,1000], ...]' : screenshots into out/ (server on :8766 in this folder)
const { chromium } = require('/usr/lib/node_modules/@playwright/cli/node_modules/playwright-core');
const shots = JSON.parse(process.argv[2]);
(async () => {
  const b = await chromium.launch({ executablePath: '/usr/bin/chromium', args: ['--use-gl=angle', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'] });
  for (const [name, q, w, h] of shots) {
    const p = await b.newPage({ viewport: { width: w, height: h } });
    const errs = []; p.on('pageerror', e => errs.push(String(e))); p.on('console', m => { if (m.type() === 'error') errs.push(m.text()); });
    await p.goto(`http://127.0.0.1:8766/index.html?${q}`);
    try { await p.waitForFunction('window.done === true', null, { timeout: 180000 }); } catch (e) { errs.push('timeout'); }
    await p.screenshot({ path: `out/${name}.png` });
    console.log(name, errs.slice(0, 3).join(' | ') || 'ok');
    await p.close();
  }
  await b.close();
})();
