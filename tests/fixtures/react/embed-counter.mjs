import { readFile, writeFile } from 'node:fs/promises';
const [source, output] = process.argv.slice(2);
const bytes = await readFile(source);
const lines = [];
for (let i = 0; i < bytes.length; i += 24) {
  lines.push([...bytes.subarray(i, i + 24)].map(n => `'\\x${n.toString(16).padStart(2, '0')}'`).join(',') + ',');
}
await writeFile(output, `static constexpr char elate_counter_bundle[] = {\n${lines.join('\n')}\n};\n`);
