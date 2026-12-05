// SPDX-License-Identifier: GPL-2.0-only
// Host-only SVG compiler. Install @resvg/resvg-js through the host toolchain.
const fs = require('fs');
const {Resvg} = require('@resvg/resvg-js');
const [source, width, height] = process.argv.slice(2);
const svg = fs.readFileSync(source, 'utf8').replaceAll('currentColor', 'white');
const result = new Resvg(svg, {fitTo: {mode: 'width', value: Number(width)}, font: {loadSystemFonts: false}}).render();
process.stdout.write(result.asPng());
