import {createRequire} from 'node:module';
import {fileURLToPath} from 'node:url';
const path = value => fileURLToPath(new URL(value,import.meta.url));
const {build} = createRequire(new URL('../../../packages/react/package.json',import.meta.url))('esbuild');
// No arguments regenerates both checked-in offline bundles. CMake builds one named output.
const jobs=process.argv[2]?[[process.argv[3]==='chrome'?'./workbench.jsx':'./color-tool.jsx',process.argv[2]]]:
  [['./color-tool.jsx',path('./color-tool.js')],['./workbench.jsx',path('./workbench.js')]];
for(const [entry,outfile] of jobs) await build({entryPoints:[path(entry)],outfile,platform:'neutral',target:'es2020',
  format:'iife',bundle:true,jsx:'automatic',minify:true,charset:'ascii',legalComments:'inline',mainFields:['module','main'],
  alias:{'elate/react/color-picker':path('../../../packages/react/components/color-picker.jsx'),'elate/react':path('../../../packages/react/react_adapter.js')},nodePaths:[path('../../../packages/react/node_modules')],
  loader:{'.css':'text'},define:{'process.env.NODE_ENV':'"production"'}});
