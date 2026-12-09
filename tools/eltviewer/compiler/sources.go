package main

import (
	"encoding/json"
	"io"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"unicode/utf8"

	"github.com/evanw/esbuild/pkg/api"
)

const perSourceLimit = 256 * 1024

type transformFailure struct{ messages []api.Message }

func jsString(value string) string {
	encoded, _ := json.Marshal(value)
	return string(encoded)
}

// Development-only source snapshots. Do not expose absolute paths, package sources
// or symlink targets outside the selected project's root.
func viewerSources(root, renderer string) api.Plugin {
	base, _ := filepath.EvalSymlinks(root)
	return api.Plugin{Name: "elate-viewer-sources", Setup: func(build api.PluginBuild) {
		var mu sync.Mutex
		files := map[string]string{}
		bytes := 0
		build.OnStart(func() (api.OnStartResult, error) {
			mu.Lock()
			files = map[string]string{}
			bytes = 0
			mu.Unlock()
			return api.OnStartResult{}, nil
		})
		build.OnResolve(api.OnResolveOptions{Filter: `^elt-viewer-source-runtime/jsx-dev-runtime$`},
			func(api.OnResolveArgs) (api.OnResolveResult, error) {
				return api.OnResolveResult{Path: filepath.Join(renderer, "inspect_jsx_runtime.js")}, nil
			})
		build.OnResolve(api.OnResolveOptions{Filter: `^elt-viewer-source-registry$`},
			func(api.OnResolveArgs) (api.OnResolveResult, error) {
				return api.OnResolveResult{Path: filepath.Join(renderer, "inspect_source.js")}, nil
			})
		build.OnResolve(api.OnResolveOptions{Filter: `^elt-viewer-source-file:`},
			func(args api.OnResolveArgs) (api.OnResolveResult, error) {
				mu.Lock()
				_, ok := files[args.Path]
				mu.Unlock()
				if !ok {
					return api.OnResolveResult{}, nil
				}
				return api.OnResolveResult{Path: args.Path, Namespace: "elt-source"}, nil
			})
		build.OnLoad(api.OnLoadOptions{Filter: ".*", Namespace: "elt-source"},
			func(args api.OnLoadArgs) (api.OnLoadResult, error) {
				mu.Lock()
				js := files[args.Path]
				mu.Unlock()
				return api.OnLoadResult{Contents: &js, Loader: api.LoaderJS}, nil
			})
		build.OnLoad(api.OnLoadOptions{Filter: `(?i)\.(?:[jt]sx|css)$`, Namespace: "file"},
			func(args api.OnLoadArgs) (api.OnLoadResult, error) {
				path, err := filepath.EvalSymlinks(args.Path)
				if base == "" || err != nil {
					return api.OnLoadResult{}, nil
				}
				rel, err := filepath.Rel(base, path)
				name := filepath.ToSlash(rel)
				if err != nil || filepath.IsAbs(rel) || len(name) > 240 ||
					!utf8.ValidString(name) || strings.ContainsAny(name, "\\:") ||
					strings.IndexFunc(name, func(ch rune) bool { return ch < 32 || ch == 127 }) >= 0 {
					return api.OnLoadResult{}, nil
				}
				for _, part := range strings.Split(name, "/") {
					if part == "" || strings.HasPrefix(part, ".") || part == "node_modules" {
						return api.OnLoadResult{}, nil
					}
				}
				file, err := os.Open(path)
				if err != nil {
					return api.OnLoadResult{}, nil
				}
				defer file.Close()
				info, err := file.Stat()
				if err != nil || !info.Mode().IsRegular() || info.Size() > perSourceLimit {
					return api.OnLoadResult{}, nil
				}
				data, err := io.ReadAll(io.LimitReader(file, perSourceLimit+1))
				if err != nil || len(data) > perSourceLimit || !utf8.Valid(data) {
					return api.OnLoadResult{}, nil
				}
				text := string(data)
				result := api.OnLoadResult{Loader: api.LoaderJS, ResolveDir: filepath.Dir(args.Path), WatchFiles: []string{args.Path, path}}
				ext := strings.ToLower(filepath.Ext(path))
				if ext == ".css" {
					js := "import * as adapter from 'elate/react';const text=" + jsString(text) +
						";export default adapter.registerStyleSource?.(text," + jsString(name) + ") ?? text;"
					result.Contents = &js
					return result, nil
				}
				ref := "elt-viewer-source-file:" + url.PathEscape(name)
				mu.Lock()
				if len(files) >= 128 || bytes+len(data) > 4*1024*1024 {
					mu.Unlock()
					return api.OnLoadResult{}, nil
				}
				files[ref] = "import {registerSource} from 'elt-viewer-source-registry';registerSource(" + jsString(name) + "," + jsString(text) + ");"
				bytes += len(data)
				mu.Unlock()
				loader := api.LoaderJSX
				if ext == ".tsx" {
					loader = api.LoaderTSX
				}
				t := api.Transform(text, api.TransformOptions{
					Loader: loader, Sourcefile: name, JSX: api.JSXAutomatic, JSXDev: true,
					JSXImportSource: "elt-viewer-source-runtime", Target: api.ES2020, Charset: api.CharsetUTF8,
				})
				if len(t.Errors) > 0 {
					result.Errors = []api.Message{{Text: "JSX transform failed", Detail: transformFailure{messages: t.Errors}}}
				} else {
					js := "import " + jsString(ref) + ";\n" + string(t.Code)
					result.Contents = &js
					result.Warnings = t.Warnings
				}
				return result, nil
			})
	}}
}
