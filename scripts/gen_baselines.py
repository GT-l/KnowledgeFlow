#!/usr/bin/env python3
"""Generate frozen baseline trees for the E12-B curriculum evaluation.

The trees are authored here in a compact form. Each category becomes a
level-1 node, its entries become level-2 nodes. Run this script whenever a
baseline needs an intentional, reviewed change; never edit generated JSON by hand.
"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent / "resources" / "eval"


def tree(topic, language, categories):
    nodes = []
    for cat_idx, (category, entries) in enumerate(categories, 1):
        cat_id = f"{topic}.c{cat_idx:02d}"
        nodes.append({
            "id": cat_id,
            "name": category.split("|")[0],
            "aliases": [a for a in category.split("|") if a],
            "category": category.split("|")[0],
            "parent_id": None,
            "level": 1,
            "is_core": True,
            "evidence_hint": "category framework",
        })
        for idx, entry in enumerate(entries, 1):
            name, _, alias_text = entry.partition("|")
            aliases = [a for a in alias_text.split(",") if a]
            nodes.append({
                "id": f"{cat_id}.n{idx:02d}",
                "name": name,
                "aliases": aliases,
                "category": category.split("|")[0],
                "parent_id": cat_id,
                "level": 2,
                "is_core": idx <= 4,
                "evidence_hint": "domain framework",
            })
    return {
        "topic": topic,
        "language": language,
        "version": "1.0-frozen",
        "categories": [c[0].split("|")[0] for c in categories],
        "nodes": nodes,
        "node_count": len(nodes),
    }


CPP = ("cpp", "zh", [
    ("基础语法|basic syntax", [
        "程序结构与main函数|程序结构,main函数,program structure",
        "变量与常量|变量,常量,variable,constant",
        "基本数据类型|数据类型,内置类型,data type",
        "运算符与表达式|运算符,表达式,operator,expression",
        "流程控制|条件判断,循环,control flow,if,for",
        "函数与参数传递|函数,参数传递,function,parameter",
        "作用域与生命周期|作用域,生命周期,scope,lifetime",
    ]),
    ("面向对象|OOP", [
        "类与对象|类,对象,class,object",
        "封装与访问控制|封装,访问修饰符,encapsulation,public,private",
        "构造函数与析构函数|构造,析构,constructor,destructor",
        "继承|继承,inheritance,基类,派生类",
        "多态|多态,polymorphism",
        "虚函数与动态绑定|虚函数,动态绑定,virtual,动态多态",
        "运算符重载|运算符重载,operator overloading",
    ]),
    ("内存管理|memory management", [
        "栈与堆|栈,堆,stack,heap",
        "指针|指针,pointer",
        "引用|引用,reference",
        "动态内存分配|new,delete,动态内存,dynamic allocation",
        "内存对齐|对齐,alignment,memory layout",
        "对象生命周期|对象生命周期,构造顺序,lifetime",
        "内存泄漏|泄漏,leak,memory leak",
    ]),
    ("指针与引用|pointers and references", [
        "指针基础|指针,pointer",
        "指针运算|指针运算,pointer arithmetic",
        "空指针与悬垂指针|空指针,悬垂指针,nullptr,dangling",
        "引用基础|引用,reference",
        "左值与右值引用|左值,右值,rvalue,lvalue",
        "const与指针|const,常量指针,const pointer",
        "函数参数中的指针与引用|参数传递,指针参数,引用参数",
    ]),
    ("RAII|资源获取即初始化", [
        "RAII概念|RAII,资源获取即初始化",
        "资源获取与释放|资源获取,资源释放,resource acquisition",
        "析构与异常安全|异常安全,exception safety,析构",
        "作用域守卫|scope guard,守卫",
        "所有权语义|所有权,ownership",
        "移动语义与RAII|移动语义,move semantics",
        "拷贝控制规则|三五零法则,rule of five,拷贝控制",
    ]),
    ("智能指针|smart pointers", [
        "unique_ptr|unique_ptr,独占指针",
        "shared_ptr|shared_ptr,共享指针",
        "weak_ptr|weak_ptr,弱引用",
        "make_unique与make_shared|make_unique,make_shared",
        "引用计数|引用计数,reference counting",
        "循环引用|循环引用,cyclic reference",
        "自定义删除器|删除器,deleter",
    ]),
    ("模板|templates", [
        "函数模板|函数模板,function template",
        "类模板|类模板,class template",
        "模板参数|模板参数,template parameter",
        "模板特化|特化,specialization",
        "可变参数模板|可变参数,variadic template",
        "SFINAE|SFINAE,替换失败",
        "Concepts|概念,concepts,C++20",
    ]),
    ("STL|标准库", [
        "容器概览|容器,container,STL",
        "vector与list|vector,list,顺序容器",
        "map与set|map,set,关联容器",
        "unordered_map|哈希表,unordered_map,hash",
        "迭代器|迭代器,iterator",
        "常用算法|算法,algorithm,sort,find",
        "string与string_view|字符串,string,string_view",
    ]),
    ("现代C++|modern C++", [
        "C++11概览|C++11,modern C++",
        "C++14特性|C++14",
        "C++17特性|C++17",
        "C++20特性|C++20",
        "Lambda表达式|lambda,匿名函数",
        "移动语义与完美转发|移动语义,完美转发,move,forward",
        "自动类型推导|auto,decltype,类型推导",
    ]),
    ("并发|concurrency", [
        "线程|thread,线程",
        "互斥锁|mutex,lock,锁",
        "条件变量|condition variable,条件变量",
        "原子操作|atomic,原子",
        "future与promise|future,promise,异步结果",
        "内存模型|内存模型,memory model,happens-before",
        "线程安全|线程安全,thread safety",
    ]),
    ("编译与链接|build and link", [
        "编译流程|编译,compile,编译过程",
        "预处理|预处理,preprocessor,宏",
        "链接器|链接,linker,链接器",
        "头文件与include|头文件,include,header",
        "静态库与动态库|静态库,动态库,static,dynamic library",
        "符号与ODR|符号,ODR,one definition rule",
        "CMake构建|CMake,构建系统,build system",
    ]),
    ("工程实践|engineering practice", [
        "调试技术|调试,debug,gdb",
        "单元测试|单元测试,unit test,gtest",
        "性能分析|性能分析,profiling,perf",
        "代码规范|代码规范,style guide",
        "设计模式|设计模式,design pattern",
        "项目结构|项目结构,目录组织",
        "版本控制|版本控制,git",
    ]),
])

PYTHON = ("python", "zh", [
    ("基础语法|basic syntax", [
        "缩进与代码块|缩进,代码块,indentation",
        "变量与赋值|变量,赋值,variable",
        "运算符|运算符,operator",
        "流程控制|条件,循环,control flow",
        "输入输出|input,print,输入输出",
    ]),
    ("数据类型|data types", [
        "数值类型|int,float,数值",
        "字符串|str,string,字符串",
        "列表|list,列表",
        "元组|tuple,元组",
        "字典|dict,字典",
    ]),
    ("函数|functions", [
        "函数定义与调用|函数,def,function",
        "参数与默认值|默认参数,参数,default argument",
        "可变参数|args,kwargs,可变参数",
        "返回值|return,返回值",
        "作用域与闭包|作用域,闭包,closure,scope",
    ]),
    ("面向对象|OOP", [
        "类与实例|类,实例,class,instance",
        "属性与方法|属性,方法,attribute,method",
        "继承|继承,inheritance",
        "多态与鸭子类型|多态,鸭子类型,duck typing",
        "魔术方法|魔术方法,魔法方法,dunder",
    ]),
    ("模块与包|modules and packages", [
        "模块导入|import,模块,module",
        "包结构|包,package",
        "__init__文件|init,包初始化",
        "相对导入|相对导入,relative import",
        "标准模块组织|模块组织,stdlib",
    ]),
    ("异常处理|exceptions", [
        "try except finally|异常捕获,try,except",
        "异常类型|异常类型,exception type",
        "自定义异常|自定义异常,custom exception",
        "with上下文管理|with,上下文管理,context manager",
        "异常链|异常链,exception chaining",
    ]),
    ("迭代器与生成器|iterators and generators", [
        "可迭代协议|可迭代,iterable",
        "迭代器|迭代器,iterator",
        "生成器函数|生成器,generator,yield",
        "yield from|yield from,委托生成",
        "生成器表达式|生成器表达式,generator expression",
    ]),
    ("装饰器|decorators", [
        "装饰器原理|装饰器,decorator",
        "函数装饰器|函数装饰器,function decorator",
        "带参装饰器|带参装饰器,decorator with arguments",
        "类装饰器|类装饰器,class decorator",
        "functools.wraps|wraps,元信息",
    ]),
    ("并发与异步|concurrency and async", [
        "threading|线程,threading",
        "asyncio|asyncio,异步IO",
        "协程|协程,coroutine,async,await",
        "锁与同步|锁,同步,lock,synchronization",
        "GIL|GIL,全局解释器锁",
    ]),
    ("标准库|standard library", [
        "os与pathlib|os,pathlib,路径",
        "collections|collections,容器",
        "datetime|datetime,日期时间",
        "json|json,序列化",
        "re正则|re,regex,正则",
    ]),
    ("虚拟环境|virtual environment", [
        "venv创建|venv,虚拟环境",
        "依赖安装|pip install,依赖",
        "requirements|requirements.txt,依赖清单",
        "包版本管理|版本,version,pip freeze",
        "环境隔离|环境隔离,isolation",
    ]),
    ("工程实践|engineering practice", [
        "项目结构|项目结构,project layout",
        "pytest与unittest|pytest,unittest,单元测试",
        "PEP8规范|PEP8,代码规范",
        "类型注解|type hints,类型注解,typing",
        "打包发布|packaging,发布,setuptools",
    ]),
])

ML = ("machine-learning", "zh", [
    ("数学基础|math foundations", [
        "线性代数|线性代数,linear algebra",
        "向量与矩阵|向量,矩阵,vector,matrix",
        "特征值与特征向量|特征值,eigenvalue",
        "微积分基础|微积分,calculus,导数",
        "梯度与偏导数|梯度,偏导,gradient",
        "概率论|概率,probability",
        "信息论|熵,信息论,entropy",
    ]),
    ("统计学|statistics", [
        "描述统计|描述统计,均值,方差",
        "概率分布|分布,distribution,正态分布",
        "抽样|抽样,sampling",
        "参数估计|估计,estimation",
        "假设检验|假设检验,hypothesis test",
        "置信区间|置信区间,confidence interval",
        "贝叶斯统计|贝叶斯,Bayes,先验后验",
    ]),
    ("监督学习|supervised learning", [
        "问题定义|监督学习,回归,分类",
        "回归问题|回归,regression",
        "分类问题|分类,classification",
        "损失函数|损失函数,loss function",
        "泛化与过拟合|泛化,过拟合,generalization",
        "交叉验证|交叉验证,cross validation",
        "正则化|正则化,regularization,L1,L2",
    ]),
    ("无监督学习|unsupervised learning", [
        "聚类概述|聚类,clustering",
        "K-means|Kmeans,K-means",
        "层次聚类|层次聚类,hierarchical",
        "DBSCAN|DBSCAN,密度聚类",
        "降维|降维,dimensionality reduction",
        "PCA|PCA,主成分分析",
        "异常检测|异常检测,outlier detection",
    ]),
    ("特征工程|feature engineering", [
        "数据清洗|清洗,cleaning",
        "缺失值处理|缺失值,missing value",
        "类别编码|编码,one-hot,encoding",
        "归一化与标准化|归一化,标准化,normalization",
        "特征选择|特征选择,feature selection",
        "特征构造|特征构造,feature engineering",
        "特征管道|pipeline,特征管道",
    ]),
    ("模型训练|model training", [
        "数据集划分|训练集,验证集,测试集,split",
        "梯度下降|梯度下降,gradient descent",
        "反向传播|反向传播,backpropagation",
        "学习率|学习率,learning rate",
        "批量与epoch|batch,epoch,mini-batch",
        "早停|early stopping,早停",
        "参数初始化|初始化,initialization",
    ]),
    ("模型评估|model evaluation", [
        "准确率与混淆矩阵|准确率,混淆矩阵,confusion matrix",
        "精确率与召回率|精确率,召回率,precision,recall",
        "F1值|F1,F-score",
        "ROC与AUC|ROC,AUC",
        "回归评估指标|MSE,RMSE,MAE,回归指标",
        "模型对比|模型对比,benchmark",
        "误差分析|误差分析,error analysis",
    ]),
    ("经典算法|classic algorithms", [
        "线性回归|线性回归,linear regression",
        "逻辑回归|逻辑回归,logistic regression",
        "决策树|决策树,decision tree",
        "随机森林|随机森林,random forest",
        "支持向量机|SVM,支持向量机",
        "朴素贝叶斯|朴素贝叶斯,Naive Bayes",
        "梯度提升|GBDT,XGBoost,梯度提升",
    ]),
    ("深度学习基础|deep learning basics", [
        "神经元与感知机|感知机,perceptron,神经元",
        "激活函数|激活函数,ReLU,sigmoid",
        "多层前馈网络|多层网络,MLP",
        "卷积神经网络|CNN,卷积",
        "循环神经网络|RNN,LSTM,循环网络",
        "优化器|优化器,SGD,Adam",
        "深度正则化|Dropout,批量归一化,正则化",
    ]),
    ("模型优化与实践项目|optimization and projects", [
        "超参数调优|超参数,网格搜索,随机搜索",
        "模型压缩|剪枝,量化,压缩",
        "项目流程|端到端,项目流程",
        "探索性数据分析|EDA,数据探索",
        "部署与推理|部署,推理,serving",
    ]),
])

SIGNAL = ("signal-processing", "zh", [
    ("信号与系统|signals and systems", [
        "连续与离散信号|连续信号,离散信号,signal",
        "线性时不变系统|LTI,线性时不变",
        "卷积|卷积,convolution",
        "冲激响应|冲激响应,impulse response",
        "频率响应|频率响应,frequency response",
        "系统稳定性|稳定性,stability",
        "傅里叶级数|傅里叶级数,Fourier series",
    ]),
    ("傅里叶分析|Fourier analysis", [
        "傅里叶变换|傅里叶变换,Fourier transform",
        "离散时间傅里叶变换|DTFT,离散时间傅里叶",
        "离散傅里叶变换|DFT,离散傅里叶",
        "FFT|FFT,快速傅里叶变换",
        "频谱|频谱,spectrum",
        "短时傅里叶|STFT,短时傅里叶",
        "窗函数|窗函数,window function",
    ]),
    ("采样与量化|sampling and quantization", [
        "采样定理|采样定理,奈奎斯特,Nyquist",
        "混叠|混叠,aliasing",
        "采样率转换|采样率,重采样,resampling",
        "量化|量化,quantization",
        "量化误差|量化误差,quantization error",
        "抗混叠滤波|抗混叠,anti-aliasing",
        "重建|信号重建,reconstruction",
    ]),
    ("滤波|filtering", [
        "滤波器分类|滤波器,filter,低通,高通",
        "FIR滤波器|FIR,有限冲激响应",
        "IIR滤波器|IIR,无限冲激响应",
        "巴特沃斯滤波器|Butterworth,巴特沃斯",
        "切比雪夫滤波器|Chebyshev,切比雪夫",
        "设计指标|截止频率,阻带,通带",
        "自适应滤波|自适应滤波,adaptive filter",
    ]),
    ("变换与谱分析|transforms and spectral analysis", [
        "拉普拉斯变换|拉普拉斯,Laplace",
        "Z变换|Z变换,Z-transform",
        "小波变换|小波,wavelet",
        "功率谱密度|功率谱,PSD",
        "谱估计|谱估计,spectral estimation",
        "时频分析|时频,time-frequency",
        "希尔伯特变换|希尔伯特,Hilbert",
    ]),
    ("数字实现|digital implementation", [
        "差分方程|差分方程,difference equation",
        "传递函数|传递函数,transfer function",
        "Z域分析|Z域,z-domain",
        "滤波器系数|系数,coefficient",
        "定点与浮点|定点,浮点,fixed point",
        "实时处理|实时,real-time",
        "算法复杂度|复杂度,complexity",
    ]),
    ("应用|applications", [
        "音频处理|音频,audio",
        "图像处理基础|图像,image",
        "通信系统|通信,communication",
        "生物医学信号|ECG,生物医学",
        "语音识别基础|语音,speech",
    ]),
])

if __name__ == "__main__":
    ROOT.mkdir(parents=True, exist_ok=True)
    for spec in (CPP, PYTHON, ML, SIGNAL):
        topic = spec[0]
        data = tree(*spec)
        out = ROOT / f"baseline_{topic}.json"
        out.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        print(f"{out.name}: {data['node_count']} nodes / {len(data['categories'])} categories")
