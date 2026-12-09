import { createRequire } from 'node:module';
import { rename, unlink, writeFile } from 'node:fs/promises';
import { join } from 'node:path';
import { setTimeout } from 'node:timers/promises';

import { bundleOptions } from './bundle_options.mjs';

const [input, channel] = process.argv.slice(2);
if (!input || !channel) process.exit(2);
const limit = 16 * 1024 * 1024;
const resultPath = join(channel, 'result');
const nextPath = join(channel, 'pending');
let sequence = 0;

// Only the latest complete result is visible. Each Viewer selection owns its own directory.
async function publish(kind, content) {
  let bytes = Buffer.from(content);
  if (bytes.length > limit) {
    kind = 'error';
    bytes = Buffer.from('JSX output exceeds 16 MiB');
  }
  await writeFile(nextPath, Buffer.concat([Buffer.from(`${++sequence} ${kind}\n`), bytes]));
  for (let attempt = 0; ; ++attempt) {
    try {
      await rename(nextPath, resultPath);
      return;
    } catch (error) {
      // Win32 may briefly hold the old file open while the Viewer reads its snapshot.
      if (attempt >= 40 || !['EACCES', 'EPERM', 'EBUSY'].includes(error.code)) throw error;
      await setTimeout(25);
    }
  }
}

try {
  // The Viewer launches this tool directly. Never run package scripts, configs, or a project-selected binary.
  delete process.env.ESBUILD_BINARY_PATH;
  const require = createRequire(new URL('../../packages/react/package.json', import.meta.url));
  const declared = require('../../packages/react/package.json');
  let esbuild;
  try {
    // A relative require here is anchored to Elate's dedicated checkout, with no global fallback.
    esbuild = require('./node_modules/esbuild');
    for (const [name, version] of Object.entries({ ...declared.dependencies, ...declared.devDependencies })) {
      if (require(`./node_modules/${name}/package.json`).version !== version) throw new Error(`Expected ${name} ${version}`);
    }
  } catch (error) {
    throw new Error('JSX needs the Elate development dependencies: npm --prefix packages/react ci --ignore-scripts', {cause:error});
  }

  const options = await bundleOptions(esbuild, input);
  const context = await esbuild.context({
    ...options,
    outfile: join(channel, 'preview.js'),
    write: false,
    logLevel: 'silent',
    plugins: [...options.plugins, {
      name: 'elate-viewer-watch-results',
      setup(build) {
        build.onEnd(async result => {
          try {
            if (result.errors.length) {
              const errors = result.errors.flatMap(error => error.detail?.errors ?? [error]);
              const first = errors[0];
              const where = first.location ? `${first.location.file}:${first.location.line}:${first.location.column + 1}: ` : '';
              const messages = await esbuild.formatMessages(errors, {kind:'error', color:false});
              await publish('error', (where + first.text.split('\n')[0] + '\n' + messages.join('')).slice(0, 8192));
            } else if (result.outputFiles?.length === 1) {
              await publish('bundle', result.outputFiles[0].contents);
            } else {
              await publish('error', 'JSX did not generate one self-contained JavaScript bundle');
            }
          } catch (error) {
            // If the private result channel broke, do not leave the Viewer waiting forever.
            console.error(error);
            process.exit(1);
          }
        });
      },
    }],
  });
  await context.watch(); // Includes the initial build and changes to all resolved inputs.

  let manual = false;
  setInterval(async () => {
    if (manual) return;
    manual = true;
    try {
      await unlink(join(channel, 'rebuild'));
      await context.rebuild(); // onEnd publishes, including compiler errors.
    } catch (error) {
      if (error.code !== 'ENOENT' && !error.errors) {
        console.error(error);
        process.exit(1);
      }
    } finally {
      manual = false;
    }
  }, 85);
} catch (error) {
  await publish('error', String(error.message ?? error).slice(0, 8192));
  process.exitCode = 1;
}
