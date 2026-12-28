// The README / ficsit.app banner, the 1024px logo and the line-up of every building (docs/media), from render-icons-blender.py's
// 1024px renders in assets/renders. Run: node scripts/make-banner.mjs   (see brand.mjs for what it needs)
import {banner, draw, lineup, logo} from './brand.mjs';
const render = n => `assets/renders/T_Hyperspawner${n}_512.png`, ink = '#4C5208';
await draw({
  'banner.png': banner({name: 'Hyperspawner', tagline: 'Unlimited items and fluids for testing builds', floor: '#D9DD94', ink,
    models: [[render('Fluid'), 62, 24, 72], [render('ItemSink'), 156, 22, 80], [render('Item'), 0, 4, 88], [render('FluidSink'), 108, 0, 76]]}),
  'logo.png': logo([[render('Item'), 0, 14, 80], [render('FluidSink'), 58, 0, 70]]),
  'lineup.png': lineup(ink, [[render('Item'), 'Item Spawner', 'any item, up to 240,000 / min', {cell: 178}], [render('Fluid'), 'Fluid Spawner', 'any fluid, as fast as the pipe takes', {cell: 210, width: 174}],
    [render('ItemSink'), 'Item Sink', 'takes up to 240,000 / min', {cell: 178}], [render('FluidSink'), 'Fluid Sink', 'drains a pipe at full flow', {cell: 178}]], {columns: 4, picture: 170, note: 15}),
});
