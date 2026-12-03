package main

import (
	_ "embed"
	"fmt"
	"math"
	"strings"
	"time"

	"github.com/dop251/goja"
	"github.com/evanw/esbuild/pkg/api"
)

//go:embed bench.js
var benchJS string

//go:embed event.json
var eventJSON string

func main() {
	vm := goja.New()
	if _, err := vm.RunString(benchJS); err != nil {
		panic(err)
	}
	b := vm.Get("B").ToObject(vm)
	for _, name := range []string{"fib", "tables", "strings", "closures"} {
		f, _ := goja.AssertFunction(b.Get(name))
		f(goja.Undefined())
		best := math.MaxFloat64
		for i := 0; i < 5; i++ {
			t := time.Now()
			f(goja.Undefined())
			best = math.Min(best, float64(time.Since(t).Microseconds())/1000)
		}
		fmt.Printf("%-10s %8.1f ms\n", name, best)
	}
	mk, _ := goja.AssertFunction(vm.Get("mkstates"))
	states, _ := mk(goja.Undefined(), vm.ToValue(300))
	on, _ := goja.AssertFunction(vm.Get("on_event"))
	ev := vm.ToValue(eventJSON)
	n := 20000
	t := time.Now()
	for i := 0; i < n; i++ {
		on(goja.Undefined(), states, ev)
	}
	fmt.Printf("%-10s %8.1f us per event (JSON.parse in engine)\n", "ha300", float64(time.Since(t).Microseconds())/float64(n))
	vm.Set("rf", func(x int64) int64 { return x + 1 })
	t = time.Now()
	vm.RunString("{ const f = rf; for (let i = 0; i < 2000000; i++) f(i); }")
	fmt.Printf("%-10s %8.0f ns per JS->Go call\n", "call", float64(time.Since(t).Nanoseconds())/2e6)

	ts := `interface Light { id: string; on: boolean }
export const lights: Light[] = [{ id: "light.desk", on: true }];
export function label(l: Light): string { return l.on ? "on" : "off" }` + "\n"
	big := ""
	for i := 0; i < 50; i++ { big += strings.NewReplacer("Light", fmt.Sprintf("Light%d", i), "lights", fmt.Sprintf("lights%d", i), "label", fmt.Sprintf("label%d", i)).Replace(ts) }
	t = time.Now()
	r := api.Transform(big, api.TransformOptions{Loader: api.LoaderTS})
	fmt.Printf("%-10s %8.2f ms to strip types from %d lines of TS (errors: %d)\n", "esbuild", float64(time.Since(t).Microseconds())/1000, 4*50, len(r.Errors))
}
