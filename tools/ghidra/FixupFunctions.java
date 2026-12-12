// Create functions at code pointers that auto-analysis missed:
//  - immediate operands pointing into an executable block (callback tables built in code)
//  - dwords in initialized non-executable blocks pointing into an executable block
// Optional args: extra hex addresses to force as function starts.
import ghidra.app.script.GhidraScript;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import ghidra.program.model.mem.*;
import ghidra.program.model.scalar.Scalar;
import java.util.*;

public class FixupFunctions extends GhidraScript {
    AddressSetView exec;

    boolean isExec(Address a) { return a != null && exec.contains(a); }

    int tryCreate(Address a) throws Exception {
        if (!isExec(a)) return 0;
        if (getFunctionAt(a) != null) return 0;
        Function containing = getFunctionContaining(a);
        if (containing != null && !containing.getEntryPoint().equals(a)) {
            // pointer into the middle of an existing function: only accept if no instruction overlaps oddly
            Instruction ins = getInstructionAt(a);
            if (ins == null) return 0;
        }
        if (getInstructionAt(a) == null) {
            if (getDataAt(a) != null && getDataAt(a).isDefined()) return 0;
            if (!disassemble(a)) return 0;
        }
        Function f = createFunction(a, null);
        return f != null ? 1 : 0;
    }

    @Override
    public void run() throws Exception {
        Memory mem = currentProgram.getMemory();
        AddressSet ex = new AddressSet();
        for (MemoryBlock b : mem.getBlocks()) if (b.isExecute()) ex.add(b.getStart(), b.getEnd());
        exec = ex;
        Set<Address> cand = new TreeSet<>();
        AddressFactory af = currentProgram.getAddressFactory();
        AddressSpace sp = af.getDefaultAddressSpace();
        for (String s : getScriptArgs()) cand.add(sp.getAddress(Long.parseLong(s.replace("0x", ""), 16)));
        // immediates in code
        InstructionIterator it = currentProgram.getListing().getInstructions(true);
        while (it.hasNext()) {
            Instruction ins = it.next();
            String mn = ins.getMnemonicString();
            if (mn.startsWith("CALL") || mn.startsWith("J")) continue;
            for (int i = 0; i < ins.getNumOperands(); i++) {
                for (Object o : ins.getOpObjects(i)) {
                    if (o instanceof Scalar) {
                        long v = ((Scalar) o).getUnsignedValue();
                        try {
                            Address a = sp.getAddress(v);
                            if (isExec(a)) cand.add(a);
                        } catch (Exception e) { }
                    }
                }
            }
        }
        // pointers in data blocks
        for (MemoryBlock b : mem.getBlocks()) {
            if (b.isExecute() || !b.isInitialized()) continue;
            Address p = b.getStart();
            while (p.add(3).compareTo(b.getEnd()) <= 0) {
                try {
                    long v = mem.getInt(p) & 0xffffffffL;
                    Address a = sp.getAddress(v);
                    if (isExec(a)) cand.add(a);
                } catch (Exception e) { }
                p = p.add(4);
            }
        }
        int made = 0;
        for (Address a : cand) {
            try { made += tryCreate(a); } catch (Exception e) { }
        }
        println("candidates " + cand.size() + ", functions created " + made);
    }
}
