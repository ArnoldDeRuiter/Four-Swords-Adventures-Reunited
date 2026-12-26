// Packing and unpacking files

async function through(data, stream) {
    return new Uint8Array(await new Response(new Blob([data]).stream().pipeThrough(stream)).arrayBuffer());
}
const pack = data => through(data, new CompressionStream('deflate'));
const unpack = data => through(data, new DecompressionStream('deflate'));
const gzip = data => through(data, new CompressionStream('gzip'));

function fromBase64(text) {
    const characters = atob(text), data = new Uint8Array(characters.length);
    for (let i = 0; i < data.length; i++) data[i] = characters.charCodeAt(i);
    return data;
}

const CRC_TABLE = Uint32Array.from({ length: 256 }, (_, n) => {
    for (let bit = 0; bit < 8; bit++) n = n & 1 ? n >>> 1 ^ 0xEDB88320 : n >>> 1;
    return n;
});
function crc32(data) {
    let crc = 0xFFFFFFFF;
    for (let i = 0; i < data.length; i++) crc = CRC_TABLE[(crc ^ data[i]) & 255] ^ crc >>> 8;
    return ~crc >>> 0;
}

function join(parts) {
    const all = new Uint8Array(parts.reduce((size, p) => size + p.length, 0));
    let at = 0;
    for (const p of parts) { all.set(p, at); at += p.length; }
    return all;
}

// A zip file, with its contents as they are: they're compressed already
function zip(files) {
    const parts = [], list = [], day = (2026 - 1980) << 9 | 1 << 5 | 1;
    let at = 0;
    for (const [name, data] of files) {
        const text = new TextEncoder().encode(name), common = new Uint8Array(26), v = new DataView(common.buffer);
        v.setUint16(0, 20, true); v.setUint16(2, 0x800, true); v.setUint16(8, day, true);
        v.setUint32(10, crc32(data), true); v.setUint32(14, data.length, true); v.setUint32(18, data.length, true); v.setUint16(22, text.length, true);
        parts.push(Uint8Array.of(0x50, 0x4B, 3, 4), common, text, data);
        const entry = new Uint8Array(46), e = new DataView(entry.buffer);
        entry.set([0x50, 0x4B, 1, 2, 20, 0]); entry.set(common, 6); e.setUint32(42, at, true);
        list.push(entry, text);
        at += 30 + text.length + data.length;
    }
    const table = join(list), end = new Uint8Array(22), v = new DataView(end.buffer);
    end.set([0x50, 0x4B, 5, 6]);
    v.setUint16(8, files.length, true); v.setUint16(10, files.length, true); v.setUint32(12, table.length, true); v.setUint32(16, at, true);
    return new Blob([...parts, table, end], { type: 'application/zip' });
}
