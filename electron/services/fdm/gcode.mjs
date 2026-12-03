// Reads the sliced G-code once: job facts for preflight and line batches for the
// layer preview both come from these same bytes.
const modelRoles = new Set(['Perimeter', 'External perimeter', 'Overhang perimeter', 'Internal infill', 'Solid infill', 'Top solid infill', 'Ironing', 'Bridge infill', 'Gap fill', 'Thin wall']);

export function parseGcode(text) {
  const meta = {}, groups = new Map(), layerZ = [], tools = new Map(), changes = [];
  const bounds = { min: [Infinity, Infinity, Infinity], max: [-Infinity, -Infinity, -Infinity] };
  let x = 0, y = 0, z = 0, e = 0, relative = false, tool = 0, role = 'Custom', layer = -1;
  const group = key => { if (!groups.has(key)) groups.set(key, { positions: [], layers: [] }); return groups.get(key); };
  const usage = () => { if (!tools.has(tool)) tools.set(tool, { tool, modelExtrusionMm: 0, extrusionMm: 0, segments: 0 }); return tools.get(tool); };
  const segment = (nx, ny, nz, extruded) => {
    // Start and end G-code (purge, parking) and the wipe tower are real moves of
    // the job but not the model, so the preview keeps them in groups of their own.
    const custom = layer < 0 || role === 'Custom';
    const target = group(custom ? 'custom' : extruded <= 0 ? 'travel' : role === 'Wipe tower' ? `tower:${tool}` : `extrude:${tool}`);
    target.positions.push(x, y, z, nx, ny, nz); target.layers.push(Math.max(0, layer));
    if (extruded > 0) {
      const used = usage(); used.extrusionMm += extruded; used.segments++;
      if (modelRoles.has(role)) used.modelExtrusionMm += extruded;
      if (!custom) for (const point of [[x, y, z], [nx, ny, nz]]) point.forEach((value, axis) => { bounds.min[axis] = Math.min(bounds.min[axis], value); bounds.max[axis] = Math.max(bounds.max[axis], value); });
    }
    x = nx; y = ny; z = nz;
  };
  for (const raw of text.split('\n')) {
    if (raw.startsWith(';')) {
      if (raw.startsWith(';LAYER_CHANGE')) { layer++; layerZ.push(z); }
      else if (raw.startsWith(';Z:')) { if (layer >= 0) layerZ[layer] = Number(raw.slice(3)); }
      else if (raw.startsWith(';TYPE:')) role = raw.slice(6).trim();
      else { const match = /^; ([a-z_0-9 ()\[\]]+?) = (.*)$/.exec(raw); if (match) meta[match[1]] = match[2].trim(); }
      continue;
    }
    const line = raw.split(';', 1)[0].trim(); if (!line) continue;
    const words = line.split(/\s+/), command = words[0];
    if (/^T\d+$/.test(command)) {
      const next = Number(command.slice(1));
      if (next !== tool && layer >= 0) changes.push({ layer, from: tool, to: next, position: [x, y, z] });
      tool = next; continue;
    }
    if (command === 'M83') { relative = true; continue; }
    if (command === 'M82') { relative = false; continue; }
    if (!['G0', 'G1', 'G2', 'G3', 'G92'].includes(command)) continue;
    const value = {}; for (const word of words.slice(1)) value[word[0]] = Number(word.slice(1));
    if (command === 'G92') { if (value.E !== undefined) e = value.E; continue; }
    const nx = value.X ?? x, ny = value.Y ?? y, nz = value.Z ?? z;
    const extruded = value.E === undefined ? 0 : relative ? value.E : value.E - e;
    if (value.E !== undefined && !relative) e = value.E;
    if (nx === x && ny === y && nz === z) { if (extruded > 0) usage().extrusionMm += extruded; continue; }
    if ((command === 'G2' || command === 'G3') && (value.I !== undefined || value.J !== undefined)) {
      const cx = x + (value.I || 0), cy = y + (value.J || 0), radius = Math.hypot(x - cx, y - cy), start = Math.atan2(y - cy, x - cx);
      let sweep = Math.atan2(ny - cy, nx - cx) - start;
      if (command === 'G2' && sweep >= 0) sweep -= 2 * Math.PI; if (command === 'G3' && sweep <= 0) sweep += 2 * Math.PI;
      const steps = Math.max(1, Math.ceil(Math.abs(sweep) / (Math.PI / 18))), z0 = z;
      for (let i = 1; i <= steps; i++) {
        const angle = start + sweep * i / steps;
        segment(i === steps ? nx : cx + radius * Math.cos(angle), i === steps ? ny : cy + radius * Math.sin(angle), z0 + (nz - z0) * i / steps, extruded / steps);
      }
    } else segment(nx, ny, nz, extruded);
  }
  const layers = Math.max(1, layerZ.length), preview = [...groups].map(([key, { positions, layers: indices }]) => {
    // Segments are emitted in print order, so a cumulative count per layer selects a prefix.
    const layerEnds = new Uint32Array(layers); let cursor = 0;
    for (let index = 0; index < layers; index++) { while (cursor < indices.length && indices[cursor] <= index) cursor++; layerEnds[index] = cursor; }
    const [kind, id] = key.split(':');
    return { kind, tool: id === undefined ? null : Number(id), positions: Float32Array.from(positions), layerEnds };
  });
  if (changes.length) {
    const positions = [], layerEnds = new Uint32Array(layers); let cursor = 0;
    for (const change of changes) positions.push(...change.position, change.position[0], change.position[1], change.position[2] + 6);
    for (let index = 0; index < layers; index++) { while (cursor < changes.length && changes[cursor].layer <= index) cursor++; layerEnds[index] = cursor; }
    preview.push({ kind: 'toolchange', tool: null, positions: Float32Array.from(positions), layerEnds });
  }
  const list = key => (meta[key] || '').split(/[,;]/).map(item => item.trim().replace(/^"|"$/g, '')).filter(Boolean);
  const bed = list('bed_shape').map(point => point.split('x').map(Number));
  return {
    stats: {
      printerModel: meta.printer_model || null, printerProfile: meta.printer_settings_id || null, processProfile: meta.print_settings_id || null,
      filamentProfiles: list('filament_settings_id'), filamentColours: list('filament_colour'),
      bedMm: bed.length ? [Math.max(...bed.map(p => p[0])), Math.max(...bed.map(p => p[1]))] : null, heightMm: Number(meta.max_print_height) || null,
      filamentUsedMm: list('filament used [mm]').map(Number), filamentUsedG: list('filament used [g]').map(Number),
      estimatedTime: meta['estimated printing time (normal mode)'] || null, toolChanges: changes.length, layers: layerZ.length,
      tools: [...tools.values()].sort((a, b) => a.tool - b.tool), boundsMm: bounds
    },
    preview: { layers, layerZ: Float32Array.from(layerZ), groups: preview }
  };
}
