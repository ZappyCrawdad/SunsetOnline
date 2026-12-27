// Aplica nombres, tipos y comentarios desde symbols.csv al programa abierto.
// Uso: Script Manager -> carpeta ghidra_scripts -> ApplySymbols.java -> Run.
// Para registrar un hallazgo nuevo, añade una fila al CSV y vuelve a ejecutarlo:
// el script es idempotente (ejecutarlo dos veces da el mismo resultado).
//@category SunsetOnline

import java.io.File;
import java.nio.file.Files;
import java.util.List;

import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;

public class ApplySymbols extends GhidraScript {

    private static final String CSV_NAME = "symbols.csv";

    @Override
    protected void run() throws Exception {
        File csv = new File(getSourceFile().getParentFile().getFile(false), CSV_NAME);
        if (!csv.exists()) {
            printerr("No encuentro " + csv.getAbsolutePath());
            return;
        }

        List<String> lines = Files.readAllLines(csv.toPath());
        int applied = 0, failed = 0;

        for (int n = 0; n < lines.size(); n++) {
            String line = lines.get(n).trim();
            if (n == 0 || line.isEmpty() || line.startsWith("#")) {
                continue; // cabecera, lineas vacias o comentarios
            }
            // Columnas: address,kind,name,comment (el comentario puede llevar comas)
            String[] cols = line.split(",", 4);
            if (cols.length < 3) {
                printerr("Linea " + (n + 1) + " mal formada: " + line);
                failed++;
                continue;
            }
            try {
                Address addr = toAddr(cols[0].trim());
                applyRow(addr, cols[1].trim(), cols[2].trim(), cols.length > 3 ? cols[3].trim() : "");
                applied++;
            }
            catch (Exception e) {
                printerr("Linea " + (n + 1) + " (" + cols[2] + "): " + e.getMessage());
                failed++;
            }
        }
        println("Listo: " + applied + " simbolos aplicados, " + failed + " con error.");
    }

    private void applyRow(Address addr, String kind, String name, String comment) throws Exception {
        switch (kind) {
            case "func":
                Function f = getFunctionAt(addr);
                if (f == null) {
                    disassemble(addr);
                    f = createFunction(addr, name);
                }
                if (f == null) {
                    throw new Exception("no se pudo crear la funcion en " + addr);
                }
                f.setName(name, SourceType.USER_DEFINED);
                break;
            case "byte":
                setData(addr, ByteDataType.dataType);
                rename(addr, name);
                break;
            case "dword":
                setData(addr, DWordDataType.dataType);
                rename(addr, name);
                break;
            case "ptr":
                setData(addr, PointerDataType.dataType);
                rename(addr, name);
                break;
            case "label":
                rename(addr, name);
                break;
            default:
                throw new Exception("tipo desconocido '" + kind + "' (usa func, byte, dword, ptr o label)");
        }
        if (!comment.isEmpty()) {
            setPlateComment(addr, comment);
        }
    }

    // Cambia el tipo de dato solo si la direccion no tiene ya ese tipo.
    private void setData(Address addr, DataType type) throws Exception {
        Data existing = getDataAt(addr);
        if (existing != null && existing.getDataType().isEquivalent(type)) {
            return;
        }
        clearListing(addr, addr.add(type.getLength() - 1));
        createData(addr, type);
    }

    private void rename(Address addr, String name) throws Exception {
        Symbol sym = getSymbolAt(addr);
        if (sym != null && sym.getSource() != SourceType.DEFAULT) {
            if (!sym.getName().equals(name)) {
                sym.setName(name, SourceType.USER_DEFINED);
            }
            return;
        }
        createLabel(addr, name, true, SourceType.USER_DEFINED);
    }
}
