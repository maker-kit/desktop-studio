import { crc32, deflateRawSync } from 'node:zlib';

function zip(entries) {
  const files = [], central = []; let offset = 0;
  for (const [name, content] of entries) {
    const title = Buffer.from(name), raw = Buffer.from(content), data = deflateRawSync(raw), header = Buffer.alloc(30);
    header.writeUInt32LE(0x04034b50, 0); header.writeUInt16LE(20, 4); header.writeUInt16LE(8, 8); header.writeUInt32LE(crc32(raw), 14);
    header.writeUInt32LE(data.length, 18); header.writeUInt32LE(raw.length, 22); header.writeUInt16LE(title.length, 26);
    const record = Buffer.alloc(46); record.writeUInt32LE(0x02014b50, 0); record.writeUInt16LE(20, 4); record.writeUInt16LE(20, 6);
    header.copy(record, 10, 8, 30); record.writeUInt32LE(offset, 42);
    files.push(header, title, data); central.push(record, title); offset += 30 + title.length + data.length;
  }
  const directory = Buffer.concat(central), end = Buffer.alloc(22);
  end.writeUInt32LE(0x06054b50, 0); end.writeUInt16LE(entries.length, 8); end.writeUInt16LE(entries.length, 10);
  end.writeUInt32LE(directory.length, 12); end.writeUInt32LE(offset, 16);
  return Buffer.concat([...files, directory, end]);
}

// One object whose volumes are the project parts in world millimetres. The
// per-volume extruder is PrusaSlicer's own 3MF model config.
export function build3mf(parts) {
  const vertices = [], triangles = [], volumes = []; let vertexCount = 0, triangleCount = 0;
  for (const part of parts) {
    for (let i = 0; i < part.positions.length; i += 3) vertices.push(`<vertex x="${part.positions[i].toFixed(4)}" y="${part.positions[i + 1].toFixed(4)}" z="${part.positions[i + 2].toFixed(4)}"/>`);
    for (let i = 0; i < part.indices.length; i += 3) triangles.push(`<triangle v1="${part.indices[i] + vertexCount}" v2="${part.indices[i + 1] + vertexCount}" v3="${part.indices[i + 2] + vertexCount}"/>`);
    const first = triangleCount; vertexCount += part.positions.length / 3; triangleCount += part.indices.length / 3;
    volumes.push(`  <volume firstid="${first}" lastid="${triangleCount - 1}">\n   <metadata type="volume" key="name" value="part-${volumes.length + 1}"/>\n   <metadata type="volume" key="volume_type" value="ModelPart"/>\n   <metadata type="volume" key="extruder" value="${part.extruder}"/>\n  </volume>`);
  }
  const xml = '<?xml version="1.0" encoding="UTF-8"?>\n';
  return zip([
    ['[Content_Types].xml', `${xml}<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/></Types>`],
    ['_rels/.rels', `${xml}<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Target="/3D/3dmodel.model" Id="rel-1" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/></Relationships>`],
    ['3D/3dmodel.model', `${xml}<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02" xmlns:slic3rpe="http://schemas.slic3r.org/3mf/2017/06">\n<metadata name="slic3rpe:Version3mf">1</metadata>\n<resources><object id="1" type="model"><mesh><vertices>${vertices.join('')}</vertices><triangles>${triangles.join('')}</triangles></mesh></object></resources><build><item objectid="1" transform="1 0 0 0 1 0 0 0 1 0 0 0"/></build></model>`],
    ['Metadata/Slic3r_PE_model.config', `${xml}<config>\n <object id="1" instances_count="1">\n  <metadata type="object" key="name" value="cavo-fdm"/>\n${volumes.join('\n')}\n </object>\n</config>\n`]
  ]);
}
