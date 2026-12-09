package main

import (
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/evanw/esbuild/pkg/api"
)

func putFile(t *testing.T, dir, name, contents string) string {
	t.Helper()
	path := filepath.Join(dir, name)
	if err := os.WriteFile(path, []byte(contents), 0600); err != nil {
		t.Fatal(err)
	}
	return path
}

func nextBuild(t *testing.T, ch <-chan api.BuildResult) api.BuildResult {
	t.Helper()
	select {
	case b := <-ch:
		return b
	case <-time.After(6 * time.Second):
		t.Fatal("esbuild Watch did not rebuild")
	}
	return api.BuildResult{}
}

func TestWatchRestoresFailedDependencyAndSources(t *testing.T) {
	project, renderer := t.TempDir(), t.TempDir()
	putFile(t, renderer, "inspect_jsx_runtime.js", "export function jsxDEV(tag,props){return {tag,props}};")
	putFile(t, renderer, "inspect_source.js", "export function registerSource(name,text){(globalThis.sources??=[]).push({name,text})};")
	entry := putFile(t, project, "Entry 文件.jsx", "import {Leaf} from './Leaf.jsx'; globalThis.test=<Leaf/>;")
	results := make(chan api.BuildResult, 20)
	options := compileOptions(entry, renderer)
	options.Plugins = []api.Plugin{
		viewerSources(project, renderer),
		{Name: "capture", Setup: func(b api.PluginBuild) {
			b.OnEnd(func(r *api.BuildResult) (api.OnEndResult, error) {
				select {
				case results <- *r:
				default:
				}
				return api.OnEndResult{}, nil
			})
		}},
	}
	ctx, problem := api.Context(options)
	if problem != nil {
		t.Fatal(problem)
	}
	defer ctx.Dispose()
	if err := ctx.Watch(api.WatchOptions{}); err != nil {
		t.Fatal(err)
	}
	initial := nextBuild(t, results)
	if len(initial.Errors) == 0 || !strings.Contains(string(buildDiagnostic(initial.Errors)), "Leaf.jsx") {
		t.Fatal("initial missing import should be diagnosed")
	}
	check := func(tag string) {
		t.Helper()
		b := nextBuild(t, results)
		if len(b.Errors) != 0 {
			t.Fatal(string(buildDiagnostic(b.Errors)))
		}
		if len(b.OutputFiles) != 1 {
			t.Fatal("expected one bundle")
		}
		text := string(b.OutputFiles[0].Contents)
		if !strings.Contains(text, "Leaf.jsx") || !strings.Contains(text, "registerSource") ||
			!strings.Contains(text, tag) || strings.Contains(text, project) {
			t.Fatal("missing updated root-relative JSX sources")
		}
	}
	putFile(t, project, "Leaf.jsx", "// fresh dependent source\nexport function Leaf(){return <text>first</text>}")
	check("fresh dependent source")
	putFile(t, project, "Leaf.jsx", "export function Leaf(){return <text>broken}")
	invalid := nextBuild(t, results)
	if len(invalid.Errors) == 0 || !strings.Contains(string(buildDiagnostic(invalid.Errors)), "Leaf.jsx") {
		t.Fatal("syntax error should retain the relative filename")
	}
	putFile(t, project, "Leaf.jsx", "// recovered dependent source\nexport function Leaf(){return <text>second</text>}")
	check("recovered dependent source")
}
