from pathlib import Path

project = Path(__file__).resolve().parent.parent
root = project / 'src'
source = project / 'vendor' / 'FPV-Scout-Offline-Simulator.html'
out = project / 'dist' / 'RF-WR.html'
html = source.read_text(encoding='utf-8')
html = html.replace('<title>FPV Scout Offline Simulator</title>', '<title>RF-WR · RF Warning Receiver</title>')
html = html.replace('</style>', '\n' + (root/'rwr.css').read_text(encoding='utf-8') + '\n</style>', 1)
start = html.index('  <header>')
end = html.index('  <div class="layout">', start)
html = html[:start] + '''  <header><div><p class="eyebrow">RF-WR / RF Warning Receiver</p><h1>RF awareness. In your flight view.</h1><p class="sub">Hornet-inspired HUD · passive contact tracking · offline design lab</p></div><span class="prototype">DEVELOPMENT / SIMULATED</span></header>
  <nav class="view-tabs" aria-label="Simulator views"><button data-lab-view="rwr" aria-pressed="true">RWR cockpit</button><button data-lab-view="original" aria-pressed="false">Original Scout simulator</button></nav>
''' + html[end:]
html = html.replace('<section class="panel device-panel" aria-label="Simulated CYD">', (root/'rwr-markup.html').read_text(encoding='utf-8') + '\n<section class="panel device-panel" id="original-device" hidden aria-label="Simulated CYD">', 1)
html = html.replace('<p class="hint">Switch demo sources on or off. Set the analog band, channel and link quality to try different reception conditions.</p>', '<p class="hint">These controls generate demo observations. Contact confirmation takes two simulated scan passes.</p>', 1)
html = html.replace('<button id="restart"', '<div id="rwr-controls"></div><button id="restart"', 1)
html = html.replace('<div class="sources" id="sources">', '<div id="rwr-scenarios"></div><div class="sources" id="sources">', 1)
html = html.replace('const key = "fpv-scout-simulator-1.19";', 'const key = "rf-wr-simulator-0.1";', 1)
html = html.replace('<script>', '<script>\n' + (root/'rwr-model.js').read_text(encoding='utf-8') + '\n</script>\n<script>', 1)
html = html.replace('  open(settings.startup);\n</script>', '  open(settings.startup);\n' + (root/'rwr-ui.js').read_text(encoding='utf-8') + '\n</script>', 1)
out.parent.mkdir(parents=True, exist_ok=True)
html = html.replace('<html lang="en">', '<!-- RF-WR: GPL-3.0-only. Derived from FPV Scout; see NOTICE and LICENSE. -->\n<html lang="en">', 1)
html = '\n'.join(line.rstrip() for line in html.splitlines()) + '\n'
with out.open('w', encoding='utf-8', newline='\n') as stream:
    stream.write(html)
print(f'{out} ({out.stat().st_size:,} bytes)')
