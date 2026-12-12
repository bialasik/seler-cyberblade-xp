// Export decompiled C for every function, plus a function index.
// Usage (headless postScript): ExportDecomp.java <outdir>
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;

public class ExportDecomp extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        String outDir = args.length > 0 ? args[0] : "/tmp";
        new File(outDir).mkdirs();
        String base = currentProgram.getName();
        DecompInterface di = new DecompInterface();
        DecompileOptions opts = new DecompileOptions();
        di.setOptions(opts);
        di.toggleCCode(true);
        di.toggleSyntaxTree(false);
        di.setSimplificationStyle("decompile");
        di.openProgram(currentProgram);

        PrintWriter c = new PrintWriter(new FileWriter(new File(outDir, base + ".c")));
        PrintWriter idx = new PrintWriter(new FileWriter(new File(outDir, base + ".functions.tsv")));
        idx.println("entry\tname\tsize\tcallers\tcallees");
        FunctionManager fm = currentProgram.getFunctionManager();
        int n = 0;
        for (Function f : fm.getFunctions(true)) {
            if (monitor.isCancelled()) break;
            int callers = f.getCallingFunctions(monitor).size();
            int callees = f.getCalledFunctions(monitor).size();
            idx.println(f.getEntryPoint() + "\t" + f.getName() + "\t" + f.getBody().getNumAddresses()
                    + "\t" + callers + "\t" + callees);
            DecompileResults r = di.decompileFunction(f, 120, monitor);
            c.println("// ==== " + f.getName() + " @ " + f.getEntryPoint() + " (callers " + callers + ")");
            if (r != null && r.decompileCompleted()) {
                c.println(r.getDecompiledFunction().getC());
            } else {
                c.println("// decompilation failed: " + (r == null ? "null" : r.getErrorMessage()));
            }
            n++;
        }
        c.close();
        idx.close();
        println("Exported " + n + " functions to " + outDir);
    }
}
