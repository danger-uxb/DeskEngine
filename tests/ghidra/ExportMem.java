import ghidra.app.script.GhidraScript;
import ghidra.program.model.mem.*;
import ghidra.program.model.address.*;
import java.io.*;
public class ExportMem extends GhidraScript {
  public void run() throws Exception {
    String dir=getScriptArgs()[0];
    PrintWriter idx=new PrintWriter(new FileWriter(dir+"/index.txt"));
    for (MemoryBlock b: currentProgram.getMemory().getBlocks()){
      if(!b.isInitialized()) { idx.println(b.getName()+" "+b.getStart()+" "+b.getSize()+" uninit"); continue; }
      byte[] buf=new byte[(int)b.getSize()]; b.getBytes(b.getStart(),buf);
      SegmentedAddress sa=(SegmentedAddress)b.getStart();
      String fn=dir+"/"+b.getName().replace(':','_')+".bin";
      FileOutputStream fo=new FileOutputStream(fn); fo.write(buf); fo.close();
      idx.println(b.getName()+" "+sa.getSegment()+" "+sa.getSegmentOffset()+" "+b.getSize()+" "+fn);
    }
    idx.close();
  }
}
