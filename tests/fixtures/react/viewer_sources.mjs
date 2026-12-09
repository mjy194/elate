import assert from 'node:assert/strict';
import {mkdtemp, mkdir, writeFile, readFile, symlink, rm} from 'node:fs/promises';
import os from 'node:os';
import {join} from 'node:path';
import vm from 'node:vm';
import {execFileSync} from 'node:child_process';
import {fileURLToPath} from 'node:url';

const tmp=await mkdtemp(join(os.tmpdir(),'elt-viewer-sources-')), root=join(tmp,'app');
try {
  await mkdir(root);
  const entry=join(root,'main.jsx'), output=join(tmp,'view.js');
  const registry=fileURLToPath(new URL('../../../packages/react/inspect_source.js',import.meta.url));
  const bundler=fileURLToPath(new URL('../../../tools/eltviewer/bundle.mjs',import.meta.url));
  const secret=join(tmp,'external.jsx');
  await writeFile(secret,'// PRIVATE SOURCE COMMENT (must not be embedded)\nexport const x=<text />;');
  await symlink(secret,join(root,'link.jsx'));
  const input=`import {sourceOf} from ${JSON.stringify(registry)};
import {x as outside} from './link.jsx';
const a=<button/>; const b="中😀"; const c=<button/>;
globalThis.sites=[a,c,outside].map(e=>sourceOf(e.props)||null);
`;
  function exec(extra=[]) {
    execFileSync(process.execPath,[bundler,entry,output,...extra],{stdio:'pipe'});
    return readFile(output,'utf8');
  }
  function run(js) {
    const docs=[];
    const sandbox={__elateInspector:{source(path,text){docs.push([path,text]);return docs.length;}}};
    vm.runInNewContext(js,sandbox);
    return {docs,sites:JSON.parse(JSON.stringify(sandbox.sites))};
  }
  await writeFile(entry,input);
  let js=await exec(), data=run(js);
  assert.deepEqual(data.docs,[['main.jsx',input]]);
  const line=input.split('\n')[2];
  assert.deepEqual(data.sites,[[1,3,line.indexOf('<button')+1],[1,3,line.lastIndexOf('<button')+1],null]);
  assert.equal(js.includes('PRIVATE SOURCE COMMENT'),false);
  await writeFile(entry,'\n\n'+input);
  data=run(await exec());
  assert.deepEqual(data.sites,[[1,5,line.indexOf('<button')+1],[1,5,line.lastIndexOf('<button')+1],null]);
  assert.ok(data.docs[0][1].startsWith('\n\n'));
  data=run(await exec(['--no-sources']));
  assert.deepEqual(data.docs,[]);
  assert.deepEqual(data.sites,[null,null,null]);
  console.log('JSX positions, UTF-16 columns, rebundle, symlink scope and no-sources OK');
} finally {
  // Only the disposable fixture directory created by this test.
  await rm(tmp,{recursive:true,force:true});
}
