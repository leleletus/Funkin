package nx.macro;

#if macro
import haxe.macro.Context;
import haxe.macro.Expr;
import haxe.macro.ExprTools;
import haxe.macro.Type;

/**
 * Build-time patches applied to library classes on Switch, versioned in this repo instead of editing the
 * unpinned local library copies. Each patch matches the exact stock code and fails the build if it does not
 * find it exactly once, so a library update can never silently drop or misapply it.
 *
 * Registered from project.hxp (configureCustomMacros) with addMetadata('@:build(...)', '<library class>').
 */
class NXLibraryPatches
{
  /**
   * lime.graphics.Image: route the two decode calls through nx.NXImageDecode (single-copy decode, INC-49).
   * Disable with -Dnx_legacy_image_decode for A/B tests.
   */
  public static function singleCopyImageDecode():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_legacy_image_decode')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var found:Map<String, Int> = ['__fromFile' => 0, '__fromBytes' => 0];
    for (field in fields)
    {
      if (!found.exists(field.name)) continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = rewriteDecodeCalls(f.expr, field.name, found);
        default:
      }
    }
    for (name => count in found)
    {
      if (count != 1)
      {
        Context.fatalError('NXLibraryPatches: expected exactly one stock NativeCFFI.lime_image_load_* call with an empty ImageBuffer in lime.graphics.Image.$name, found $count. Update the patch for this lime version.',
          Context.currentPos());
      }
    }
    // Marker checked by requirePatched(): proves the patch really ran in this compilation.
    Context.getLocalClass().get().meta.add(':nxPatched', [], Context.currentPos());
    return fields;
  }

  /**
   * The only native upload in openfl.display3D.textures.TextureBase.__uploadFromImage (TextureBase.hx:428). The html5
   * branches around it are already removed by the parser when build macros run.
   */
  static final STOCK_IMAGE_UPLOAD_ARGS:Array<String> = [
    'gl.TEXTURE_2D', '0', 'internalFormat', 'image.buffer.width', 'image.buffer.height', '0', 'format', 'gl.UNSIGNED_BYTE', 'image.data'
  ];

  /**
   * openfl.display3D.textures.TextureBase: route the single full-image glTexImage2D of __uploadFromImage through
   * nx.NXTextureUpload (row-band uploads, INC-49). Disable with -Dnx_legacy_texture_upload for A/B tests.
   */
  public static function bandedTextureUpload():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_legacy_texture_upload')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var count:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != '__uploadFromImage') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = rewriteImageUpload(f.expr, count);
        default:
      }
    }
    if (count[0] != 1)
    {
      Context.fatalError('NXLibraryPatches: expected exactly one stock gl.texImage2D(${STOCK_IMAGE_UPLOAD_ARGS.join(", ")}) in openfl.display3D.textures.TextureBase.__uploadFromImage, found ${count[0]}. Update the patch for this OpenFL version.',
        Context.currentPos());
    }
    Context.getLocalClass().get().meta.add(':nxBanded', [], Context.currentPos());
    return fields;
  }

  /**
   * openfl.display3D.textures.TextureBase: drop the GL_TEXTURE_LOD_BIAS call from __setSamplerState. The Switch context
   * is OpenGL ES, where that texture parameter does not exist: every sampler state change raised GL_INVALID_ENUM (the
   * 0x500 seen every frame), which also hid real GL errors from the upload checks. OpenFL never sets a bias other than
   * 0, so nothing changes on screen. Disable with -Dnx_stock_lod_bias for A/B tests.
   */
  public static function glesSamplerState():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_stock_lod_bias')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var count:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != '__setSamplerState') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = removeLodBias(f.expr, count);
        default:
      }
    }
    if (count[0] != 1)
    {
      Context.fatalError('NXLibraryPatches: expected exactly one stock gl.texParameterf(__textureTarget, 34049, state.lodBias) in openfl.display3D.textures.TextureBase.__setSamplerState, found ${count[0]}. Update the patch for this OpenFL version.',
        Context.currentPos());
    }
    Context.getLocalClass().get().meta.add(':nxNoLodBias', [], Context.currentPos());
    return fields;
  }

  /**
   * polymod.hscript._internal.Interp (the HScript interpreter that runs every mod and game script): `return`,
   * `break` and `continue` without exceptions (INC-74).
   *
   * Stock hscript implements them by throwing an enum (`throw SReturn`), caught at the function boundary
   * (`exprReturn`), and wraps every loop iteration in a closure and a try/catch (`loopRun(() -> expr(e))`). On hxcpp a
   * thrown exception unwinds through C++ frames, which costs a lot on the Switch CPU: vs. Sonic.exe spent 25-35 ms
   * per frame inside the scripts at 1020 MHz. Here they set `nxStop` (1 break, 2 continue, 3 return) and return
   * null; a block stops at the first expression that set it, a loop clears break/continue and passes a return up,
   * and exprReturn clears it and hands back `returnValue`. Same results as stock: the value of a function without a
   * return is still its last expression, and a break or continue outside a loop still fails ("Invalid break").
   * Disable with -Dnx_hscript_exceptions for A/B tests.
   */
  public static function hscriptControlFlow():Array<Field>
  {
    if (!Context.defined('switch')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    if (!Context.defined('nx_hscript_exceptions')) applyHscriptControlFlow(fields);
    if (!Context.defined('nx_hscript_static_scan')) applyHscriptStaticNames(fields);
    if (!Context.defined('nx_hscript_import_scan')) applyHscriptImportNames(fields);
    if (!Context.defined('nx_hscript_static_blacklist_scan')) applyHscriptStaticBlacklist(fields);
    return fields;
  }

  static function applyHscriptControlFlow(fields:Array<Field>):Void
  {
    var pos = Context.currentPos();
    fields.push({name: 'nxStop', access: [], kind: FVar(macro :Int, macro 0), pos: pos});

    var bodies:Map<String, Expr> = [
      'exprReturn' => macro {
        var v:Dynamic = expr(e);
        var stop:Int = nxStop;
        nxStop = 0;
        if (stop == 3)
        {
          v = returnValue;
          returnValue = null;
        }
        else if (stop == 1) throw "Invalid break";
        else if (stop == 2) throw "Invalid continue";
        return v;
      },
      'whileLoop' => macro {
        var old = declared.length;
        while (expr(econd) == true)
        {
          expr(e);
          if (nxStop != 0)
          {
            if (nxStop == 2) nxStop = 0;
            else
            {
              if (nxStop == 1) nxStop = 0;
              break;
            }
          }
        }
        restore(old);
      },
      'doWhileLoop' => macro {
        var old = declared.length;
        do
        {
          expr(e);
          if (nxStop != 0)
          {
            if (nxStop == 2) nxStop = 0;
            else
            {
              if (nxStop == 1) nxStop = 0;
              break;
            }
          }
        }
        while (expr(econd) == true);
        restore(old);
      },
      'forLoop' => macro {
        var old = declared.length;
        declared.push({n: n, old: locals.get(n)});
        var it = makeIterator(expr(it));
        while (it.hasNext())
        {
          locals.set(n, {r: it.next()});
          expr(e);
          if (nxStop != 0)
          {
            if (nxStop == 2) nxStop = 0;
            else
            {
              if (nxStop == 1) nxStop = 0;
              break;
            }
          }
        }
        restore(old);
      },
      'forKeyValueLoop' => macro {
        var old = declared.length;
        declared.push({n: vk, old: locals.get(vk)});
        declared.push({n: vv, old: locals.get(vv)});
        var it = makeKeyValueIterator(expr(it));
        while (it.hasNext())
        {
          var v = it.next();
          locals.set(vk, {r: v.key});
          locals.set(vv, {r: v.value});
          expr(e);
          if (nxStop != 0)
          {
            if (nxStop == 2) nxStop = 0;
            else
            {
              if (nxStop == 1) nxStop = 0;
              break;
            }
          }
        }
        restore(old);
      },
    ];
    // The stock bodies these replace: they must still be the throwing versions.
    var stockMarks:Map<String, String> = [
      'exprReturn' => 'SReturn',
      'whileLoop' => 'loopRun',
      'doWhileLoop' => 'loopRun',
      'forLoop' => 'loopRun',
      'forKeyValueLoop' => 'loopRun',
    ];
    var replaced:Map<String, Bool> = [];
    var caseCount:Map<String, Int> = ['EBlock' => 0, 'EBreak' => 0, 'EContinue' => 0, 'EReturn' => 0];
    for (field in fields)
    {
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          if (bodies.exists(field.name))
          {
            if (ExprTools.toString(f.expr).indexOf(stockMarks.get(field.name)) == -1)
              Context.fatalError('NXLibraryPatches: polymod Interp.${field.name} no longer has its stock ${stockMarks.get(field.name)}. Update hscriptControlFlow for this polymod version.', pos);
            f.expr = bodies.get(field.name);
            replaced.set(field.name, true);
          }
          else if (field.name == 'expr')
          {
            f.expr = rewriteHscriptCases(f.expr, caseCount);
          }
        default:
      }
    }
    for (name in bodies.keys())
      if (!replaced.exists(name)) Context.fatalError('NXLibraryPatches: polymod Interp.$name not found. Update hscriptControlFlow for this polymod version.', pos);
    for (name => count in caseCount)
      if (count != 1) Context.fatalError('NXLibraryPatches: expected exactly one stock case $name in polymod Interp.expr, found $count. Update hscriptControlFlow for this polymod version.', pos);
    Context.getLocalClass().get().meta.add(':nxHscriptFlow', [], pos);
  }



  /**
   * polymod.hscript._internal.PolymodScriptClass.findVar: remember the names that are not variables of the script
   * (INC-74). Interp asks findVar for every identifier a scripted class reads or writes (locals, imports such as
   * FlxG or Math, functions), to see whether it is a property with a getter or setter. buildCaches already put every
   * variable of the class in _cachedVarDecls, so for any other name the stock fallback loops over all the fields of
   * the script, comparing names, and finds nothing, again on every access. Here a name that the loop did not find is
   * remembered per instance and answered at once next time. The class fields never change after parsing, so the
   * results are the same. Disable with -Dnx_hscript_findvar_scan.
   */
  public static function hscriptVarMisses():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_hscript_findvar_scan')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var pos = Context.currentPos();
    var found:Int = 0;
    for (field in fields)
    {
      if (field.name != 'findVar') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          var stock:String = ExprTools.toString(f.expr);
          for (mark in ['_cachedVarDecls.exists(name)', 'if (cacheOnly) return null', 'for (f in _c.fields)', 'case KVar(v)', 'AStatic'])
            if (stock.indexOf(mark) == -1)
              Context.fatalError('NXLibraryPatches: polymod PolymodScriptClass.findVar changed ("$mark" missing). Update hscriptVarMisses for this polymod version.', pos);
          f.expr = macro {
            if (_cachedVarDecls != null && _cachedVarDecls.exists(name)) return _cachedVarDecls.get(name);
            if (cacheOnly) return null;
            if (nxVarMisses.exists(name)) return null;
            for (f in _c.fields)
            {
              if (f.name == name)
              {
                switch (f.kind)
                {
                  case KVar(v):
                    if (excludeStatic && f.access.contains(AStatic)) return null;
                    _cachedVarDecls?.set(name, v);
                    return v;
                  case _:
                }
              }
            }
            nxVarMisses.set(name, true);
            return null;
          };
          found++;
        default:
      }
    }
    if (found != 1) Context.fatalError('NXLibraryPatches: polymod PolymodScriptClass.findVar not found. Update hscriptVarMisses.', pos);
    fields.push({name: 'nxVarMisses', access: [APrivate], kind: FVar(macro :Map<String, Bool>, macro new Map<String, Bool>()), pos: pos});

    // superHasField (INC-74): Interp asks it for every identifier it resolves and every local variable it assigns,
    // and stock answers with __superClassFieldList.indexOf(name), a linear search over every field of the parent
    // classes (hundreds for a stage). Same list, looked up in a set built from it (rebuilt if the list is replaced).
    if (!Context.defined('nx_hscript_super_scan'))
    {
      var superFound:Int = 0;
      for (field in fields)
      {
        if (field.name != 'superHasField') continue;
        switch (field.kind)
        {
          case FFun(f) if (f.expr != null):
            f.expr = rewriteSuperHasField(f.expr, [0]);
            superFound++;
          default:
        }
      }
      if (superFound != 1) Context.fatalError('NXLibraryPatches: polymod PolymodScriptClass.superHasField not found. Update hscriptVarMisses.', pos);
      fields.push({name: 'nxSuperFieldSet', access: [APrivate], kind: FVar(macro :Map<String, Bool>, macro null), pos: pos});
      fields.push({name: 'nxSuperFieldSource', access: [APrivate], kind: FVar(macro :Array<String>, macro null), pos: pos});
    }
    return fields;
  }

  static function rewriteSuperHasField(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case EReturn({expr: EBinop(OpNotEq, {expr: ECall({expr: EField({expr: EConst(CIdent('__superClassFieldList'))}, 'indexOf', _)}, [{expr: EConst(CIdent('name'))}])}, {expr: EConst(CInt('-1'))})}):
        count[0]++;
        var replacement:Expr = macro {
          if (nxSuperFieldSet == null || nxSuperFieldSource != __superClassFieldList)
          {
            nxSuperFieldSet = new Map<String, Bool>();
            for (f in __superClassFieldList) nxSuperFieldSet.set(f, true);
            nxSuperFieldSource = __superClassFieldList;
          }
          return nxSuperFieldSet.exists(name);
        };
        replacement.pos = e.pos;
        replacement;
      default:
        var out = ExprTools.map(e, (sub) -> rewriteSuperHasField(sub, count));
        out;
    };
  }

  /**
   * Interp.resolve (INC-74): a name that is a static field of the script class (the mods' `static final` constants)
   * is the very last thing stock tries, after looking up scripted classes, the class's functions, a linear search
   * over the parent's fields, and resolveField, which searches the parent's fields again, throws a String that it
   * turns into a second exception, caught by resolve to go on. A name that ended in a static field once is remembered
   * per class and resolved at once next time, after the same local variable and import checks as stock. It is only
   * remembered after the static read succeeds. Disable with -Dnx_hscript_static_scan.
   */
  static function applyHscriptStaticNames(fields:Array<Field>):Void
  {
    var pos = Context.currentPos();
    var inserted:Int = 0;
    var recorded:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != 'resolve') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          switch (f.expr.expr)
          {
            case EBlock(statements):
              for (i in 0...statements.length)
              {
                if (StringTools.startsWith(ExprTools.toString(statements[i]), 'if (getClassDecl().name == id)'))
                {
                  statements.insert(i, macro {
                    var nxCls = getClassDecl();
                    if (nxCls != null)
                    {
                      var nxNames = nxStaticNames.get(nxCls);
                      if (nxNames != null)
                      {
                        var nxFull:String = nxNames.get(id);
                        if (nxFull != null) return PolymodScriptClass.getScriptClassStaticField(nxFull, id);
                      }
                    }
                  });
                  inserted++;
                  break;
                }
              }
              f.expr = rewriteStaticReturn(f.expr, recorded);
            default:
          }
        default:
      }
    }
    if (inserted != 1 || recorded[0] != 1)
      Context.fatalError('NXLibraryPatches: polymod Interp.resolve changed (self-reference check found $inserted, static field return found ${recorded[0]}). Update applyHscriptStaticNames.', pos);
    fields.push({
      name: 'nxStaticNames',
      access: [AStatic],
      kind: FVar(macro :haxe.ds.ObjectMap<Dynamic, Map<String, String>>, macro new haxe.ds.ObjectMap<Dynamic, Map<String, String>>()),
      pos: pos
    });
  }

  static function rewriteStaticReturn(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case EReturn({expr: ECall({expr: EField({expr: EConst(CIdent('PolymodScriptClass'))}, 'getScriptClassStaticField', _)}, [{expr: EConst(CIdent('name'))}, {expr: EConst(CIdent('id'))}])}):
        count[0]++;
        var replacement:Expr = macro {
          var nxValue:Dynamic = PolymodScriptClass.getScriptClassStaticField(name, id);
          var nxNames = nxStaticNames.get(cls);
          if (nxNames == null)
          {
            nxNames = new Map<String, String>();
            nxStaticNames.set(cls, nxNames);
          }
          nxNames.set(id, name);
          return nxValue;
        };
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteStaticReturn(sub, count));
    };
  }

  /**
   * Interp.assignValue (INC-74): before every `local.field = value`, stock walks all the imports of the script class
   * to see whether `local` is the name of an imported class whose field is final. The names of the imports are kept
   * per class, and the walk only runs when the name is one of them (same check, same error).
   * Disable with -Dnx_hscript_import_scan.
   */
  static function applyHscriptImportNames(fields:Array<Field>):Void
  {
    var pos = Context.currentPos();
    var count:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != 'assignValue') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = rewriteImportLoop(f.expr, count);
        default:
      }
    }
    if (count[0] != 1) Context.fatalError('NXLibraryPatches: expected one stock `for (imp in _proxy._c.imports)` in polymod Interp.assignValue, found ${count[0]}. Update applyHscriptImportNames.', pos);
    fields.push({
      name: 'nxImportNames',
      access: [AStatic],
      kind: FVar(macro :haxe.ds.ObjectMap<Dynamic, Map<String, Bool>>, macro new haxe.ds.ObjectMap<Dynamic, Map<String, Bool>>()),
      pos: pos
    });
    fields.push({
      name: 'nxIsImportName',
      access: [AStatic],
      kind: FFun({
        args: [{name: 'c', type: macro :Dynamic}, {name: 'name', type: macro :String}],
        ret: macro :Bool,
        expr: macro {
          var names:Map<String, Bool> = nxImportNames.get(c);
          if (names == null)
          {
            names = new Map<String, Bool>();
            for (imp in (c.imports : Map<String, Dynamic>)) names.set(imp.name, true);
            nxImportNames.set(c, names);
          }
          return names.exists(name);
        }
      }),
      pos: pos
    });
  }

  static function rewriteImportLoop(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case EFor({expr: EBinop(OpIn, {expr: EConst(CIdent('imp'))}, {expr: EField({expr: EField({expr: EConst(CIdent('_proxy'))}, '_c', _)}, 'imports', _)})}, _):
        count[0]++;
        var replacement:Expr = macro if (nxIsImportName(_proxy._c, id0)) $e;
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteImportLoop(sub, count));
    };
  }

  /**
   * Interp.get/set (INC-74): every field read and write looks the object up in
   * PolymodScriptClass.blacklistedStaticFields, an ObjectMap whose keys are classes (FlxG, FlxSave...). On hxcpp an
   * ObjectMap lookup of an arbitrary object first gives it an object id, which is not cheap, and it happens for every
   * `note.x` a script reads. An instance can never be one of those keys, so the lookup is skipped when the object
   * has a class (Type.getClass is null for classes and anonymous objects, which still look it up). Same result.
   * Disable with -Dnx_hscript_static_blacklist_scan.
   */
  static function applyHscriptStaticBlacklist(fields:Array<Field>):Void
  {
    var pos = Context.currentPos();
    var count:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != 'get' && field.name != 'set') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = rewriteStaticBlacklist(f.expr, count);
        default:
      }
    }
    if (count[0] != 2) Context.fatalError('NXLibraryPatches: expected blacklistedStaticFields.exists(o) once in polymod Interp.get and once in set, found ${count[0]}. Update applyHscriptStaticBlacklist.', pos);
  }

  static function rewriteStaticBlacklist(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EField({expr: EConst(CIdent('PolymodScriptClass'))}, 'blacklistedStaticFields', _)}, 'exists', _)}, [{expr: EConst(CIdent('o'))}]):
        count[0]++;
        var replacement:Expr = macro (Type.getClass(o) == null && $e);
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteStaticBlacklist(sub, count));
    };
  }

  /**
   * polymod.util.Util.mergeAndAppendText: its two `fileSystem.exists` go through nx.NXModTextFolders, which asks once
   * per mod whether it has a `_merge` / `_append` folder at all (INC-76). Disable with -Dnx_stock_mod_text_folders.
   */
  public static function modTextFolders():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_stock_mod_text_folders')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var count:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != 'mergeAndAppendText') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = rewriteModTextExists(f.expr, count);
        default:
      }
    }
    if (count[0] != 2)
      Context.fatalError('NXLibraryPatches: expected fileSystem.exists(pathMerge(id, d)) and fileSystem.exists(pathAppend(id, d)) in polymod Util.mergeAndAppendText, found ${count[0]}. Update modTextFolders for this polymod version.', Context.currentPos());
    return fields;
  }

  static function rewriteModTextExists(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EConst(CIdent('fileSystem'))}, 'exists', _)}, [path = {expr: ECall({expr: EConst(CIdent(name))}, [{expr: EConst(CIdent('id'))}, {expr: EConst(CIdent('d'))}])}])
        if (name == 'pathMerge' || name == 'pathAppend'):
        count[0]++;
        var folder:Expr = (name == 'pathMerge') ? macro PolymodConfig.mergeFolder : macro PolymodConfig.appendFolder;
        var replacement:Expr = macro nx.NXModTextFolders.exists(fileSystem, $path, d, $folder);
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteModTextExists(sub, count));
    };
  }

  /** polymod.backends.PolymodAssetLibrary: nx.NXModTextFolders forgets its answers whenever the mods are loaded. */
  public static function modTextFoldersReset():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_stock_mod_text_folders')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var count:Int = 0;
    for (field in fields)
    {
      if (field.name != 'init' && field.name != '_clearCaches') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          var body:Expr = f.expr;
          f.expr = macro {
            nx.NXModTextFolders.clear();
            $body;
          };
          count++;
        default:
      }
    }
    if (count != 2) Context.fatalError('NXLibraryPatches: polymod PolymodAssetLibrary.init/_clearCaches not found. Update modTextFoldersReset.', Context.currentPos());
    return fields;
  }

  /**
   * openfl.text._internal.TextLayout.__position: texts already shaped with the same font and size come from
   * nx.NXTextShapes instead of HarfBuzz (INC-76). Disable with -Dnx_stock_text_shapes.
   */
  public static function textShapes():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_stock_text_shapes')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var found:Bool = false;
    for (field in fields)
    {
      if (field.name != '__position') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null && f.args.length == 0 && ExprTools.toString(f.expr).indexOf('HB.shape(__hbFont, __hbBuffer)') != -1):
          fields.push({name: 'nxShape', access: [APrivate], kind: FFun({args: [], ret: f.ret, expr: f.expr}), pos: field.pos});
          f.expr = macro {
            if (!nx.NXTextShapes.enabled || text == null || text == '' || font == null || font.src == null)
            {
              nxShape();
              return;
            }
            var nxKey:String = size + '|' + letterSpacing + '|' + autoHint + '|' + direction + '|' + script + '|' + language + '|' + text;
            var nxKnown = nx.NXTextShapes.get(font, nxKey);
            if (nxKnown != null)
            {
              // What the stock function leaves behind besides the positions: the font at this size.
              @:privateAccess font.__setSize(size);
              positions = nxKnown;
              return;
            }
            nxShape();
            nx.NXTextShapes.put(font, nxKey, text, positions);
          };
          found = true;
        default:
      }
      if (found) break;
    }
    if (!found) Context.fatalError('NXLibraryPatches: openfl TextLayout.__position no longer calls HB.shape(__hbFont, __hbBuffer). Update textShapes for this OpenFL version.', Context.currentPos());
    return fields;
  }

  /**
   * lime.utils.AssetLibrary.getBytes: files are read through nx.NXSmallFiles, which keeps the small ones Freeplay reads
   * every time it opens (INC-76). Disable with -Dnx_stock_asset_bytes.
   */
  public static function smallFiles():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('nx_stock_asset_bytes')) return null;
    var fields:Array<Field> = Context.getBuildFields();
    var count:Array<Int> = [0];
    for (field in fields)
    {
      if (field.name != 'getBytes') continue;
      switch (field.kind)
      {
        case FFun(f) if (f.expr != null):
          f.expr = rewriteBytesFromFile(f.expr, count);
        default:
      }
    }
    if (count[0] != 1) Context.fatalError('NXLibraryPatches: expected one Bytes.fromFile(getPath(id)) in lime AssetLibrary.getBytes, found ${count[0]}. Update smallFiles for this lime version.', Context.currentPos());
    return fields;
  }

  static function rewriteBytesFromFile(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EConst(CIdent('Bytes'))}, 'fromFile', _)}, [path = {expr: ECall({expr: EConst(CIdent('getPath'))}, _)}]):
        count[0]++;
        var replacement:Expr = macro nx.NXSmallFiles.read($path);
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteBytesFromFile(sub, count));
    };
  }

  // What each stock case of Interp.expr must contain (the throwing versions this patch replaces).
  static final STOCK_HSCRIPT_CASES:Map<String, Array<String>> = [
    'EBlock' => ['for (e in exprs)', 'restore(old)', 'return v'],
    'EBreak' => ['throw SBreak'],
    'EContinue' => ['throw SContinue'],
    'EReturn' => ['returnValue = ', 'throw SReturn'],
  ];

  static function rewriteHscriptCases(e:Expr, count:Map<String, Int>):Expr
  {
    switch (e.expr)
    {
      case ESwitch(subject, cases, def):
        for (c in cases)
        {
          if (c.values.length != 1) continue;
          var name:String = switch (c.values[0].expr)
          {
            case EConst(CIdent(n)): n;
            case ECall({expr: EConst(CIdent(n))}, _): n;
            default: null;
          };
          if (name == null || !STOCK_HSCRIPT_CASES.exists(name) || c.expr == null) continue;
          var stock:String = ExprTools.toString(c.expr);
          var isStock:Bool = true;
          for (mark in STOCK_HSCRIPT_CASES.get(name))
            if (stock.indexOf(mark) == -1) isStock = false;
          if (!isStock) continue;
          count.set(name, count.get(name) + 1);
          c.expr = switch (name)
          {
            case 'EBlock': macro {
                var old = declared.length;
                var v = null;
                for (e in exprs)
                {
                  v = expr(e);
                  if (nxStop != 0) break;
                }
                restore(old);
                return v;
              };
            case 'EBreak': macro {
                nxStop = 1;
                return null;
              };
            case 'EContinue': macro {
                nxStop = 2;
                return null;
              };
            default: macro {
                // An arrow function `(x) -> return v` parses as return (return v): the inner return already set
                // returnValue and nxStop, and stock never finishes the outer one (its throw cuts it short), so keep
                // the inner value instead of overwriting it with null.
                var v:Dynamic = e == null ? null : expr(e);
                if (nxStop != 0) return null;
                returnValue = v;
                nxStop = 3;
                return null;
              };
          };
        }
        return {expr: ESwitch(rewriteHscriptCases(subject, count), cases, def), pos: e.pos};
      default:
        return ExprTools.map(e, (sub) -> rewriteHscriptCases(sub, count));
    }
  }

  static function removeLodBias(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EConst(CIdent('gl'))}, 'texParameterf', _)}, args)
        if (args.length == 3 && ExprTools.toString(args[0]) == '__textureTarget' && ExprTools.toString(args[1]) == '34049'
          && ExprTools.toString(args[2]) == 'state.lodBias'):
        count[0]++;
        var replacement:Expr = macro {};
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> removeLodBias(sub, count));
    };
  }

  static function rewriteImageUpload(e:Expr, count:Array<Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EConst(CIdent('gl'))}, 'texImage2D', _)}, args) if (isStockImageUpload(args)):
        count[0]++;
        var replacement:Expr = macro nx.NXTextureUpload.upload(this, gl, internalFormat, format, image);
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteImageUpload(sub, count));
    };
  }

  static function isStockImageUpload(args:Array<Expr>):Bool
  {
    if (args.length != STOCK_IMAGE_UPLOAD_ARGS.length) return false;
    for (i in 0...args.length)
    {
      if (ExprTools.toString(args[i]) != STOCK_IMAGE_UPLOAD_ARGS[i]) return false;
    }
    return true;
  }

  /**
   * Build guard registered from nx.NXMain (always compiled on Switch): fails the build if lime.graphics.Image or
   * openfl.display3D.textures.TextureBase was typed without its patch (class renamed or moved by a library update, or
   * typed before the metadata from project.hxp was registered), so no stock path can come back silently. Each
   * check is skipped only by its own flag (-Dnx_legacy_image_decode, -Dnx_legacy_texture_upload, -Dnx_stock_lod_bias).
   */
  public static function requirePatched():Array<Field>
  {
    if (!Context.defined('switch') || Context.defined('display')) return null;
    var checkDecode:Bool = !Context.defined('nx_legacy_image_decode');
    var checkUpload:Bool = !Context.defined('nx_legacy_texture_upload');
    var checkLodBias:Bool = !Context.defined('nx_stock_lod_bias');
    var checkMask:Bool = !Context.defined('nx_stock_mask_shader');
    if (!checkDecode && !checkUpload && !checkLodBias && !checkMask) return null;
    // onGenerate runs once with every type that will be generated (onAfterTyping can be called again with only the
    // types added by other macros, which does not include lime.graphics.Image).
    Context.onGenerate(function(types) {
      var found:Bool = false;
      var patched:Bool = false;
      var textureFound:Bool = false;
      var texturePatched:Bool = false;
      var lodBiasPatched:Bool = false;
      var maskShaders:Map<String, Bool> = ['openfl.display._internal.Context3DMaskShader' => false, 'openfl.display._internal.Context3DAlphaMaskShader' => false];
      for (type in types)
      {
        switch (type)
        {
          case TInst(ref, _):
            var cls = ref.get();
            var path:String = cls.pack.join('.') + '.' + cls.name;
            if (path == 'lime.graphics.Image')
            {
              found = true;
              patched = cls.meta.has(':nxPatched');
            }
            else if (maskShaders.exists(path))
            {
              // Patched = the header from project.hxp is there and the stock sources still expand #pragma header.
              // OpenFL keeps the shader metadata on the constructor.
              var ctor = cls.constructor != null ? cls.constructor.get() : null;
              var pragma:Bool = false;
              if (ctor != null)
                for (entry in ctor.meta.get())
                  if (entry.name == ':glVertexSource' && entry.params.length == 1)
                    pragma = Std.string(ExprTools.getValue(entry.params[0])).indexOf('#pragma header') != -1;
              var headers:Bool = ctor != null && ctor.meta.has(':glVertexHeader') && ctor.meta.has(':glFragmentHeader');
              if (headers && !pragma)
                Context.fatalError('NXLibraryPatches: $path no longer uses #pragma header in its vertex source; the mask header patch (project.hxp) would declare everything twice. Remove it.', Context.currentPos());
              maskShaders.set(path, headers && pragma);
            }
            else if (path == 'openfl.display3D.textures.TextureBase')
            {
              textureFound = true;
              texturePatched = cls.meta.has(':nxBanded');
              lodBiasPatched = cls.meta.has(':nxNoLodBias');
            }
          default:
        }
      }
      if (checkDecode && (!found || !patched))
      {
        Context.fatalError('NXLibraryPatches: lime.graphics.Image was ${found ? "typed without the single-copy decode patch" : "not found"}. Check configureCustomMacros in project.hxp.',
          Context.currentPos());
      }
      if (checkUpload && (!textureFound || !texturePatched))
      {
        Context.fatalError('NXLibraryPatches: openfl.display3D.textures.TextureBase was ${textureFound ? "typed without the banded upload patch" : "not found"}. Check configureCustomMacros in project.hxp.',
          Context.currentPos());
      }
      if (checkMask)
      {
        for (path => patchedMask in maskShaders)
        {
          if (!patchedMask)
            Context.fatalError('NXLibraryPatches: $path was typed without the mask shader headers (or not found). Check configureCustomMacros in project.hxp.', Context.currentPos());
        }
      }
      if (checkLodBias && (!textureFound || !lodBiasPatched))
      {
        Context.fatalError('NXLibraryPatches: openfl.display3D.textures.TextureBase was ${textureFound ? "typed without the GLES sampler state patch" : "not found"}. Check configureCustomMacros in project.hxp.',
          Context.currentPos());
      }
    });
    return null;
  }

  static function rewriteDecodeCalls(e:Expr, fieldName:String, found:Map<String, Int>):Expr
  {
    return switch (e.expr)
    {
      case ECall({expr: EField({expr: EConst(CIdent('NativeCFFI'))}, fn, _)}, [arg, buffer])
        if ((fn == 'lime_image_load_file' || fn == 'lime_image_load_bytes') && isStockEmptyBuffer(buffer)):
        found.set(fieldName, found.get(fieldName) + 1);
        var target:String = (fn == 'lime_image_load_file') ? 'loadFile' : 'loadBytes';
        var replacement:Expr = macro nx.NXImageDecode.$target($arg);
        replacement.pos = e.pos;
        replacement;
      default:
        ExprTools.map(e, (sub) -> rewriteDecodeCalls(sub, fieldName, found));
    };
  }

  /**
   * Matches `new ImageBuffer(new UInt8Array(Bytes.alloc(0)))`.
   */
  static function isStockEmptyBuffer(e:Expr):Bool
  {
    return switch (e.expr)
    {
      case ENew({name: 'ImageBuffer'}, [{expr: ENew({name: 'UInt8Array'}, [{expr: ECall({expr: EField({expr: EConst(CIdent('Bytes'))}, 'alloc', _)}, [{expr: EConst(CInt('0'))}])}])}]):
        true;
      default:
        false;
    };
  }
}
#end
