// The optional compiler is a separate c-shared library, never part of libelt.
package main

/*
#include <stdlib.h>
#define ELT_COMPILER_TYPES_ONLY
#include "abi.h"
*/
import "C"

import (
	"fmt"
	"path/filepath"
	"strings"
	"sync"
	"unicode/utf8"
	"unsafe"

	"github.com/evanw/esbuild/pkg/api"
)

const outputLimit = 16 << 20

type snapshot struct {
	kind  C.int
	bytes []byte
}

type buildSession struct {
	compiler       api.BuildContext
	mu             sync.Mutex
	latest         *snapshot
	closed         bool
	manual, repeat bool
}

func buildDiagnostic(messages []api.Message) []byte {
	var expanded []api.Message
	for _, message := range messages {
		if nested, ok := message.Detail.(transformFailure); ok {
			expanded = append(expanded, nested.messages...)
		} else {
			expanded = append(expanded, message)
		}
	}
	if len(expanded) == 0 {
		return []byte("JSX build failed without a diagnostic")
	}
	first := expanded[0]
	heading := strings.SplitN(first.Text, "\n", 2)[0]
	if p := first.Location; p != nil {
		heading = fmt.Sprintf("%s:%d:%d: %s", p.File, p.Line, p.Column+1, heading)
	}
	body := heading + "\n" + strings.Join(api.FormatMessages(expanded, api.FormatMessagesOptions{Kind: api.ErrorMessage}), "")
	if len(body) > 32768 {
		body = body[:32768]
		for !utf8.ValidString(body) {
			body = body[:len(body)-1]
		}
	}
	return []byte(body)
}

func (s *buildSession) finished(result *api.BuildResult) (api.OnEndResult, error) {
	output := snapshot{kind: C.ELT_COMPILER_DIAGNOSTIC}
	switch {
	case len(result.Errors) != 0:
		output.bytes = buildDiagnostic(result.Errors)
	case len(result.OutputFiles) != 1:
		output.bytes = []byte("Expected one self-contained Elate JavaScript bundle")
	case len(result.OutputFiles[0].Contents) > outputLimit:
		output.bytes = []byte("JSX output exceeds 16 MiB")
	default:
		output = snapshot{kind: C.ELT_COMPILER_BUNDLE, bytes: result.OutputFiles[0].Contents}
	}
	s.mu.Lock()
	defer s.mu.Unlock()
	if !s.closed {
		s.latest = &output
	}
	return api.OnEndResult{}, nil
}

func compileOptions(entry, renderer string) api.BuildOptions {
	packages := filepath.Join(renderer, "node_modules")
	return api.BuildOptions{
		EntryPoints:   []string{entry},
		AbsWorkingDir: filepath.Dir(entry),
		Alias: map[string]string{
			"elate/react":              filepath.Join(renderer, "react_adapter.js"),
			"elate/react/color-picker": filepath.Join(renderer, "components", "color-picker.jsx"),
			"react":                    filepath.Join(packages, "react"),
		},
		NodePaths: []string{packages},
		Bundle:    true, JSX: api.JSXAutomatic, Platform: api.PlatformNeutral, Format: api.FormatIIFE,
		MainFields: []string{"module", "main"}, Loader: map[string]api.Loader{".css": api.LoaderText},
		Define:        map[string]string{"process.env.NODE_ENV": "\"production\""},
		LegalComments: api.LegalCommentsInline, LogLevel: api.LogLevelSilent, Write: false,
	}
}

var sessions = struct {
	sync.Mutex
	next C.elt_compiler
	byID map[C.elt_compiler]*buildSession
}{byID: make(map[C.elt_compiler]*buildSession)}

func lookup(id C.elt_compiler) *buildSession {
	sessions.Lock()
	defer sessions.Unlock()
	return sessions.byID[id]
}

func readPath(p *C.char, n C.size_t) (string, error) {
	if p == nil || n == 0 || n > 32768 {
		return "", fmt.Errorf("Invalid UTF-8 path length")
	}
	path := C.GoStringN(p, C.int(n))
	if !utf8.ValidString(path) || strings.IndexByte(path, 0) >= 0 || !filepath.IsAbs(path) {
		return "", fmt.Errorf("Expected an absolute NUL-free UTF-8 path")
	}
	return filepath.Clean(path), nil
}

func copyResult(out *C.elt_compiler_buffer, value []byte) {
	if out != nil && len(value) > 0 {
		out.data = (*C.char)(C.CBytes(value))
		out.length = C.size_t(len(value))
	}
}

func guard(status *C.int, out *C.elt_compiler_buffer) {
	if problem := recover(); problem != nil {
		*status = C.ELT_COMPILER_ERROR
		copyResult(out, []byte(fmt.Sprintf("Elate JSX compiler: %v", problem)))
	}
}

//export elt_compiler_abi
func elt_compiler_abi() C.uint32_t { return C.ELT_COMPILER_ABI }

//export elt_compiler_create
func elt_compiler_create(p *C.char, pn C.size_t, r *C.char, rn C.size_t, id *C.elt_compiler, diag *C.elt_compiler_buffer) (status C.int) {
	defer guard(&status, diag)
	if id == nil || diag == nil {
		return C.ELT_COMPILER_ERROR
	}
	*id = 0
	*diag = C.elt_compiler_buffer{}
	entry, err := readPath(p, pn)
	if err != nil {
		copyResult(diag, []byte(err.Error()))
		return C.ELT_COMPILER_ERROR
	}
	renderer, err := readPath(r, rn)
	if err != nil {
		copyResult(diag, []byte(err.Error()))
		return C.ELT_COMPILER_ERROR
	}
	options := compileOptions(entry, renderer)
	s := new(buildSession)
	options.Plugins = []api.Plugin{
		viewerSources(filepath.Dir(entry), renderer),
		{Name: "elate-results", Setup: func(build api.PluginBuild) { build.OnEnd(s.finished) }},
	}
	ctx, message := api.Context(options)
	if message != nil {
		copyResult(diag, buildDiagnostic(message.Errors))
		return C.ELT_COMPILER_ERROR
	}
	s.compiler = ctx
	sessions.Lock()
	defer sessions.Unlock()
	sessions.next++
	*id = sessions.next
	sessions.byID[*id] = s
	return C.ELT_COMPILER_OK
}

//export elt_compiler_watch
func elt_compiler_watch(id C.elt_compiler, diag *C.elt_compiler_buffer) (status C.int) {
	defer guard(&status, diag)
	if diag == nil {
		return C.ELT_COMPILER_ERROR
	}
	*diag = C.elt_compiler_buffer{}
	s := lookup(id)
	if s == nil {
		return C.ELT_COMPILER_ERROR
	}
	if err := s.compiler.Watch(api.WatchOptions{}); err != nil {
		copyResult(diag, []byte(err.Error()))
		return C.ELT_COMPILER_ERROR
	}
	return C.ELT_COMPILER_OK
}

//export elt_compiler_rebuild
func elt_compiler_rebuild(id C.elt_compiler) (status C.int) {
	defer guard(&status, nil)
	s := lookup(id)
	if s == nil {
		return C.ELT_COMPILER_ERROR
	}
	// Keep cancellation possible even while a manual rebuild is in flight.
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.closed {
		return C.ELT_COMPILER_ERROR
	}
	s.latest = nil
	if s.manual {
		s.repeat = true
	} else {
		s.manual = true
		go func() {
			for {
				s.compiler.Rebuild()
				s.mu.Lock()
				if !s.repeat || s.closed {
					s.manual = false
					s.mu.Unlock()
					return
				}
				s.repeat = false
				s.mu.Unlock()
			}
		}()
	}
	return C.ELT_COMPILER_OK
}

//export elt_compiler_take
func elt_compiler_take(id C.elt_compiler, kind *C.int, out *C.elt_compiler_buffer) (status C.int) {
	defer guard(&status, out)
	if kind == nil || out == nil {
		return C.ELT_COMPILER_ERROR
	}
	*out = C.elt_compiler_buffer{}
	s := lookup(id)
	if s == nil {
		return C.ELT_COMPILER_ERROR
	}
	s.mu.Lock()
	result := s.latest
	s.latest = nil
	s.mu.Unlock()
	if result == nil {
		return C.ELT_COMPILER_EMPTY
	}
	*kind = result.kind
	copyResult(out, result.bytes)
	return C.ELT_COMPILER_OK
}

//export elt_compiler_destroy
func elt_compiler_destroy(id C.elt_compiler) {
	sessions.Lock()
	s := sessions.byID[id]
	delete(sessions.byID, id)
	sessions.Unlock()
	if s == nil {
		return
	}
	s.mu.Lock()
	s.closed = true
	s.latest = nil
	s.mu.Unlock()
	s.compiler.Cancel()
	s.compiler.Dispose()
}

//export elt_compiler_free
func elt_compiler_free(out *C.elt_compiler_buffer) {
	if out != nil {
		C.free(unsafe.Pointer(out.data))
		*out = C.elt_compiler_buffer{}
	}
}

func main() {}
