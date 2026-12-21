#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <regex>

#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/hmac.h>
#include <openssl/err.h>
#include <openssl/rsa.h>

#ifdef _WIN32
#include <openssl/applink.c>
#include <windows.h>
#include <conio.h>
#include <io.h>
#else
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#endif



namespace fs = std::filesystem;
using Bytes = std::vector<unsigned char>;

static constexpr std::size_t MAX_STRING = 4096;
static constexpr std::uint32_t MAX_RECORDS = 100000;
static constexpr char DB_MAGIC[8] = {'A','T','T','D','B','0','1','\0'};
static constexpr char ENC_MAGIC[8] = {'A','T','E','N','C','0','1','\0'};

static std::string opensslError(const std::string& prefix) {
    unsigned long e = ERR_get_error();
    if (!e) return prefix;
    char buf[256]{};
    ERR_error_string_n(e, buf, sizeof(buf));
    return prefix + ": " + buf;
}

static void ensure(bool cond, const std::string& message) {
    if (!cond) throw std::runtime_error(message);
}

class Person {
protected:
    std::string fullName_;
public:
    explicit Person(std::string fullName = {}) : fullName_(std::move(fullName)) {}
    virtual ~Person() = default;
    const std::string& fullName() const { return fullName_; }
    virtual std::string role() const = 0;
};

class Student final : public Person {
    int admissionYear_{};
    std::string group_, recordBook_, institute_, department_;
public:
    Student() = default;
    Student(std::string name, int year, std::string group, std::string book,
            std::string institute, std::string department)
        : Person(std::move(name)), admissionYear_(year), group_(std::move(group)),
          recordBook_(std::move(book)), institute_(std::move(institute)), department_(std::move(department)) {}
    std::string role() const override { return "студент"; }
    int admissionYear() const { return admissionYear_; }
    const std::string& group() const { return group_; }
    const std::string& recordBook() const { return recordBook_; }
    const std::string& institute() const { return institute_; }
    const std::string& department() const { return department_; }
};

class Teacher final : public Person {
    std::string position_, subdivision_;
public:
    Teacher() = default;
    Teacher(std::string name, std::string position, std::string subdivision)
        : Person(std::move(name)), position_(std::move(position)), subdivision_(std::move(subdivision)) {}
    std::string role() const override { return "преподаватель"; }
    const std::string& position() const { return position_; }
    const std::string& subdivision() const { return subdivision_; }
};

class Kafedra {
    std::string alias_, name_;
public:
    Kafedra() = default;
    Kafedra(std::string alias, std::string name) : alias_(std::move(alias)), name_(std::move(name)) {}
    const std::string& alias() const { return alias_; }
    const std::string& name() const { return name_; }
};

class Subject {
    std::string name_, department_;
public:
    Subject() = default;
    Subject(std::string name, std::string department) : name_(std::move(name)), department_(std::move(department)) {}
    const std::string& name() const { return name_; }
    const std::string& department() const { return department_; }
};

class Date {
    std::string iso_;
public:
    Date() = default;
    explicit Date(std::string iso) : iso_(std::move(iso)) {}
    const std::string& str() const { return iso_; }
    bool valid() const {
        static const std::regex re(R"(^(\d{4})-(0[1-9]|1[0-2])-([0-2]\d|3[01])$)");
        std::smatch m;
        if (!std::regex_match(iso_, m, re)) return false;
        const int year = std::stoi(m[1].str());
        const int month = std::stoi(m[2].str());
        const int day = std::stoi(m[3].str());
        static const int days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
        int limit = days[month-1];
        const bool leap = (year%400==0) || (year%4==0 && year%100!=0);
        if (month==2 && leap) limit=29;
        return day>=1 && day<=limit;
    }
};

enum class AssessmentType : std::uint8_t { Test = 0, Exam = 1 };

class Result {
    std::uint32_t id_{};
    std::string studentBook_, teacherName_, teacherPosition_, teacherUnit_, discipline_;
    int semester_{};
    AssessmentType type_{AssessmentType::Exam};
    Date date_;
    int grade_{}; // exam: 2..5, test: 0=not passed, 1=passed
public:
    Result() = default;
    Result(std::uint32_t id, std::string book, std::string teacher, std::string position,
           std::string unit, std::string discipline, int semester, AssessmentType type,
           Date date, int grade)
        : id_(id), studentBook_(std::move(book)), teacherName_(std::move(teacher)),
          teacherPosition_(std::move(position)), teacherUnit_(std::move(unit)),
          discipline_(std::move(discipline)), semester_(semester), type_(type),
          date_(std::move(date)), grade_(grade) {}
    std::uint32_t id() const { return id_; }
    const std::string& studentBook() const { return studentBook_; }
    const std::string& teacherName() const { return teacherName_; }
    const std::string& teacherPosition() const { return teacherPosition_; }
    const std::string& teacherUnit() const { return teacherUnit_; }
    const std::string& discipline() const { return discipline_; }
    int semester() const { return semester_; }
    AssessmentType type() const { return type_; }
    const Date& date() const { return date_; }
    int grade() const { return grade_; }
    void setGrade(int g) { grade_ = g; }
    bool debt() const { return type_ == AssessmentType::Exam ? grade_ == 2 : grade_ == 0; }
    bool goodOrExcellent() const { return type_ == AssessmentType::Exam ? grade_ >= 4 : grade_ == 1; }
    static bool validGrade(AssessmentType t, int g) {
        return t == AssessmentType::Exam ? (g >= 2 && g <= 5) : (g == 0 || g == 1);
    }
    friend std::ostream& operator<<(std::ostream& os, const Result& r) {
        os << "#" << r.id_ << " | " << r.studentBook_ << " | " << r.discipline_
           << " | семестр " << r.semester_ << " | " << r.date_.str() << " | ";
        if (r.type_ == AssessmentType::Exam) os << "экзамен";
        else os << "зачет";
        os << " | " << (r.type_ == AssessmentType::Exam ? std::to_string(r.grade_) : (r.grade_ ? "зачтено" : "не зачтено"));
        return os;
    }
};

struct Enrollment {
    std::string studentBook, discipline;
    int semester{};
};

class Journal {
    std::vector<Student> students_;
    std::vector<Teacher> teachers_;
    std::vector<Kafedra> departments_;
    std::vector<Subject> subjects_;
    std::vector<Enrollment> enrollments_;
    std::vector<Result> results_;
    std::uint32_t nextId_{1};
public:
    const auto& students() const { return students_; }
    const auto& teachers() const { return teachers_; }
    const auto& departments() const { return departments_; }
    const auto& subjects() const { return subjects_; }
    const auto& enrollments() const { return enrollments_; }
    const auto& results() const { return results_; }
    std::uint32_t nextId() const { return nextId_; }
    void setNextId(std::uint32_t n) { nextId_ = n; }
    std::vector<Student>& mutableStudents() { return students_; }
    std::vector<Teacher>& mutableTeachers() { return teachers_; }
    std::vector<Kafedra>& mutableDepartments() { return departments_; }
    std::vector<Subject>& mutableSubjects() { return subjects_; }
    std::vector<Enrollment>& mutableEnrollments() { return enrollments_; }
    std::vector<Result>& mutableResults() { return results_; }

    const Student* student(const std::string& book) const {
        auto it = std::find_if(students_.begin(), students_.end(), [&](const Student& s){ return s.recordBook() == book; });
        return it == students_.end() ? nullptr : &*it;
    }
    bool addStudent(const Student& s) {
        if (s.fullName().empty() || s.recordBook().empty() || s.group().empty() || student(s.recordBook())) return false;
        students_.push_back(s); return true;
    }
    bool addEnrollment(const Enrollment& e) {
        if (!student(e.studentBook) || e.discipline.empty() || e.semester < 1 || e.semester > 12) return false;
        auto it = std::find_if(enrollments_.begin(), enrollments_.end(), [&](const Enrollment& x){
            return x.studentBook == e.studentBook && x.discipline == e.discipline && x.semester == e.semester;
        });
        if (it != enrollments_.end()) return false;
        enrollments_.push_back(e); return true;
    }
    bool addResult(const Result& input) {
        if (!student(input.studentBook()) || input.discipline().empty() || input.semester() < 1 ||
            input.semester() > 12 || !input.date().valid() || !Result::validGrade(input.type(), input.grade())) return false;
        Result r(nextId_++, input.studentBook(), input.teacherName(), input.teacherPosition(), input.teacherUnit(),
                 input.discipline(), input.semester(), input.type(), input.date(), input.grade());
        results_.push_back(r);
        if (!addEnrollment({r.studentBook(), r.discipline(), r.semester()})) {
            // Existing enrollment is expected; no duplicate is added.
        }
        auto ti = std::find_if(teachers_.begin(), teachers_.end(), [&](const Teacher& t){ return t.fullName() == r.teacherName(); });
        if (ti == teachers_.end()) teachers_.emplace_back(r.teacherName(), r.teacherPosition(), r.teacherUnit());
        auto si = std::find_if(subjects_.begin(), subjects_.end(), [&](const Subject& s){ return s.name() == r.discipline(); });
        if (si == subjects_.end()) subjects_.emplace_back(r.discipline(), "");
        return true;
    }
    bool editGrade(std::uint32_t id, int value) {
        auto it = std::find_if(results_.begin(), results_.end(), [&](const Result& r){ return r.id() == id; });
        if (it == results_.end() || !Result::validGrade(it->type(), value)) return false;
        it->setGrade(value); return true;
    }
    bool removeResult(std::uint32_t id) {
        const auto n = results_.size();
        results_.erase(std::remove_if(results_.begin(), results_.end(), [&](const Result& r){ return r.id() == id; }), results_.end());
        return n != results_.size();
    }

    struct DebtItem { const Student* student{}; int semester{}; std::string status; };
    std::vector<DebtItem> debts(const std::string& discipline) const {
        std::vector<DebtItem> out;
        for (const auto& e : enrollments_) {
            if (e.discipline != discipline) continue;
            const Student* s = student(e.studentBook);
            if (!s) continue;

            // Если за одну сессию сохранено несколько попыток, учитывается
            // последняя по дате запись как актуальный результат аттестации.
            const Result* latest = nullptr;
            for (const auto& r : results_) {
                if (r.studentBook() == e.studentBook && r.discipline() == e.discipline &&
                    r.semester() == e.semester && (!latest || r.date().str() >= latest->date().str()))
                    latest = &r;
            }
            if (!latest) out.push_back({s, e.semester, "нет результата"});
            else if (latest->debt())
                out.push_back({s, e.semester, latest->type() == AssessmentType::Exam ? "оценка 2" : "не зачтено"});
        }
        return out;
    }
    std::map<std::string, std::vector<const Student*>> goodStudents() const {
        // Номера двух последних сессий определяются по всем назначениям и
        // результатам, чтобы не потерять сессию, в которой результат отсутствует.
        std::set<int, std::greater<int>> semesters;
        for (const auto& e : enrollments_) semesters.insert(e.semester);
        for (const auto& r : results_) semesters.insert(r.semester());
        if (semesters.size() < 2) return {};
        auto it = semesters.begin(); const int last = *it++; const int previous = *it;

        std::map<std::string, std::vector<const Student*>> out;
        for (const auto& s : students_) {
            bool seenLast = false, seenPrevious = false, valid = true;
            for (int sem : {last, previous}) {
                bool hasEnrollment = false;
                for (const auto& e : enrollments_) {
                    if (e.studentBook != s.recordBook() || e.semester != sem) continue;
                    hasEnrollment = true;
                    const Result* latest = nullptr;
                    for (const auto& r : results_) {
                        if (r.studentBook() == s.recordBook() && r.discipline() == e.discipline &&
                            r.semester() == sem && (!latest || r.date().str() >= latest->date().str()))
                            latest = &r;
                    }
                    if (!latest || !latest->goodOrExcellent()) valid = false;
                }
                if (sem == last) seenLast = hasEnrollment;
                if (sem == previous) seenPrevious = hasEnrollment;
            }
            if (valid && seenLast && seenPrevious) out[s.group()].push_back(&s);
        }
        return out;
    }
    std::vector<const Result*> statement(const std::string& discipline) const {
        std::vector<const Result*> out;
        for (const auto& r : results_) if (r.discipline() == discipline) out.push_back(&r);
        std::sort(out.begin(), out.end(), [](const Result* a, const Result* b){
            if (a->semester() != b->semester()) return a->semester() < b->semester();
            if (a->date().str() != b->date().str()) return a->date().str() < b->date().str();
            return a->studentBook() < b->studentBook();
        });
        return out;
    }
};

class Writer {
public:
    Bytes b;
    void u8(std::uint8_t v) { b.push_back(v); }
    void u32(std::uint32_t v) { for(int i=0;i<4;i++) b.push_back((v>>(i*8))&0xff); }
    void str(const std::string& s) {
        ensure(s.size() <= MAX_STRING, "Слишком длинная строка при сериализации");
        u32(static_cast<std::uint32_t>(s.size())); b.insert(b.end(), s.begin(), s.end());
    }
};
class Reader {
    const Bytes& b_; std::size_t p_{0};
public:
    explicit Reader(const Bytes& b): b_(b) {}
    std::uint8_t u8() { ensure(p_ < b_.size(), "Поврежденный файл: неожиданный конец"); return b_[p_++]; }
    std::uint32_t u32() { ensure(b_.size()-p_ >= 4, "Поврежденный файл: нет uint32"); std::uint32_t v=0; for(int i=0;i<4;i++) v|=std::uint32_t(b_[p_++])<<(i*8); return v; }
    std::string str() { auto n=u32(); ensure(n<=MAX_STRING && b_.size()-p_>=n, "Поврежденный файл: некорректная длина строки"); std::string s(b_.begin()+p_, b_.begin()+p_+n); p_+=n; return s; }
    bool done() const { return p_ == b_.size(); }
};

static Bytes serialize(const Journal& db) {
    Writer w;
    for (char c : DB_MAGIC) w.u8(static_cast<unsigned char>(c));
    w.u32(1); w.u32(db.nextId());
    w.u32(static_cast<std::uint32_t>(db.students().size()));
    for (const auto& s : db.students()) {
        w.str(s.fullName()); w.u32(static_cast<std::uint32_t>(s.admissionYear()));
        w.str(s.group()); w.str(s.recordBook()); w.str(s.institute()); w.str(s.department());
    }
    w.u32(static_cast<std::uint32_t>(db.teachers().size()));
    for (const auto& t : db.teachers()) { w.str(t.fullName()); w.str(t.position()); w.str(t.subdivision()); }
    w.u32(static_cast<std::uint32_t>(db.departments().size()));
    for (const auto& k : db.departments()) { w.str(k.alias()); w.str(k.name()); }
    w.u32(static_cast<std::uint32_t>(db.subjects().size()));
    for (const auto& s : db.subjects()) { w.str(s.name()); w.str(s.department()); }
    w.u32(static_cast<std::uint32_t>(db.enrollments().size()));
    for (const auto& e : db.enrollments()) { w.str(e.studentBook); w.str(e.discipline); w.u32(e.semester); }
    w.u32(static_cast<std::uint32_t>(db.results().size()));
    for (const auto& r : db.results()) {
        w.u32(r.id()); w.str(r.studentBook()); w.str(r.teacherName()); w.str(r.teacherPosition());
        w.str(r.teacherUnit()); w.str(r.discipline()); w.u32(r.semester()); w.u8(static_cast<std::uint8_t>(r.type()));
        w.str(r.date().str()); w.u32(static_cast<std::uint32_t>(r.grade()));
    }
    return w.b;
}

static Journal deserialize(const Bytes& bytes) {
    Reader r(bytes); char magic[8]; for(auto& c:magic)c=static_cast<char>(r.u8());
    ensure(std::equal(std::begin(magic), std::end(magic), std::begin(DB_MAGIC)), "Неверная сигнатура базы данных");
    ensure(r.u32()==1, "Неподдерживаемая версия формата базы данных");
    Journal db; db.setNextId(r.u32());
    auto count = [&](const char* label){ auto n=r.u32(); ensure(n<=MAX_RECORDS, std::string("Слишком много объектов: ")+label); return n; };
    for(std::uint32_t i=0,n=count("students");i<n;i++) {
        auto name=r.str(); int year=static_cast<int>(r.u32()); auto group=r.str(); auto book=r.str(); auto institute=r.str(); auto department=r.str();
        Student s(name,year,group,book,institute,department);
        ensure(db.addStudent(s), "Некорректная или повторяющаяся запись студента");
    }
    for(std::uint32_t i=0,n=count("teachers");i<n;i++) { auto name=r.str(); auto pos=r.str(); auto unit=r.str(); db.mutableTeachers().emplace_back(name,pos,unit); }
    for(std::uint32_t i=0,n=count("departments");i<n;i++) { auto alias=r.str(); auto name=r.str(); db.mutableDepartments().emplace_back(alias,name); }
    for(std::uint32_t i=0,n=count("subjects");i<n;i++) { auto name=r.str(); auto dep=r.str(); db.mutableSubjects().emplace_back(name,dep); }
    for(std::uint32_t i=0,n=count("enrollments");i<n;i++) {
        auto book=r.str(); auto discipline=r.str(); int semester=static_cast<int>(r.u32());
        Enrollment e{book,discipline,semester};
        ensure(db.addEnrollment(e), "Некорректная запись о назначении дисциплины");
    }
    std::set<std::uint32_t> resultIds;
    std::uint32_t maxId=0;
    for(std::uint32_t i=0,n=count("results");i<n;i++) {
        auto id=r.u32(); auto book=r.str(); auto teacher=r.str(); auto pos=r.str(); auto unit=r.str(); auto disc=r.str();
        int sem=static_cast<int>(r.u32()); auto typ=r.u8(); auto date=Date(r.str()); int grade=static_cast<int>(r.u32());
        ensure(id>0 && resultIds.insert(id).second, "Повторяющийся или нулевой ID результата");
        ensure(typ<=1 && sem>=1 && sem<=12 && date.valid() && Result::validGrade(static_cast<AssessmentType>(typ),grade), "Некорректная запись результата");
        ensure(db.student(book)!=nullptr, "Результат ссылается на отсутствующего студента");
        db.mutableResults().emplace_back(id,book,teacher,pos,unit,disc,sem,static_cast<AssessmentType>(typ),date,grade);
        maxId=std::max(maxId,id);
    }
    ensure(db.nextId()>maxId, "Следующий ID результата конфликтует с существующими записями");
    ensure(r.done(), "В файле базы обнаружены лишние данные");
    return db;
}

static Bytes readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    ensure(bool(in), "Не удалось открыть файл: " + path.string());
    in.seekg(0,std::ios::end); auto sz=in.tellg();
    ensure(sz>=0 && sz<=static_cast<std::streamoff>(512*1024*1024), "Недопустимый размер файла");
    in.seekg(0); Bytes b(static_cast<std::size_t>(sz));
    if(!b.empty()) {
        in.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(b.size()));
        ensure(in.gcount() == static_cast<std::streamsize>(b.size()), "Неполное чтение файла: " + path.string());
    }
    return b;
}
static void writeFileAtomic(const fs::path& path, const Bytes& data) {
    fs::create_directories(path.parent_path().empty()?fs::path("."):path.parent_path());
    fs::path tmp=path; tmp += ".tmp";
    { std::ofstream out(tmp,std::ios::binary|std::ios::trunc); ensure(bool(out),"Не удалось создать временный файл");
      if(!data.empty()) out.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
      out.flush(); ensure(bool(out),"Ошибка записи временного файла"); }
    std::error_code ec;
    fs::rename(tmp,path,ec); // POSIX: атомарная замена существующего файла.
    if(ec) {
        // На Windows rename не всегда заменяет существующий файл. Сначала
        // перемещаем старую версию во временную резервную копию.
        fs::path backup=path; backup += ".bak";
        std::error_code backupEc;
        const bool hadOld=fs::exists(path);
        if(hadOld) {
            fs::remove(backup,backupEc); backupEc.clear();
            fs::rename(path,backup,backupEc);
            ensure(!backupEc,"Не удалось сохранить предыдущую базу: "+backupEc.message());
        }
        ec.clear(); fs::rename(tmp,path,ec);
        if(ec) {
            if(hadOld) { std::error_code restoreEc; fs::rename(backup,path,restoreEc); }
            throw std::runtime_error("Не удалось заменить файл: "+ec.message());
        }
        if(hadOld) { std::error_code removeEc; fs::remove(backup,removeEc); }
    }
}

static EVP_PKEY* readPublicKey(const fs::path& p) {
    FILE* f=fopen(p.string().c_str(),"rb"); ensure(f!=nullptr,"Не найден открытый ключ: "+p.string());
    EVP_PKEY* key=PEM_read_PUBKEY(f,nullptr,nullptr,nullptr); fclose(f);
    ensure(key!=nullptr,opensslError("Не удалось прочитать открытый ключ")); return key;
}
static EVP_PKEY* readPrivateKey(const fs::path& p, const std::string& pass) {
    FILE* f=fopen(p.string().c_str(),"rb"); ensure(f!=nullptr,"Не найден закрытый ключ: "+p.string());
    EVP_PKEY* key=PEM_read_PrivateKey(f,nullptr,nullptr,const_cast<char*>(pass.c_str())); fclose(f);
    ensure(key!=nullptr,opensslError("Не удалось прочитать закрытый ключ; проверьте пароль")); return key;
}
static void generateKeys(const fs::path& dir, const std::string& pass) {
    ensure(pass.size()>=10,"Пароль закрытого ключа должен содержать не менее 10 символов");
    fs::create_directories(dir);
    EVP_PKEY_CTX* ctx=EVP_PKEY_CTX_new_id(EVP_PKEY_RSA,nullptr);
    ensure(ctx!=nullptr,opensslError("EVP_PKEY_CTX_new_id"));
    EVP_PKEY* key=nullptr;
    bool ok=EVP_PKEY_keygen_init(ctx)>0 && EVP_PKEY_CTX_set_rsa_keygen_bits(ctx,4096)>0 && EVP_PKEY_keygen(ctx,&key)>0;
    EVP_PKEY_CTX_free(ctx);
    ensure(ok && key,opensslError("Генерация RSA-4096 завершилась ошибкой"));
    fs::path priv=dir/"rsa_private.pem", pub=dir/"rsa_public.pem";
    FILE* f=fopen(priv.string().c_str(),"wb"); ensure(f!=nullptr,"Не удалось создать закрытый ключ");
    int pwok=PEM_write_PrivateKey(f,key,EVP_aes_256_cbc(),
        reinterpret_cast<unsigned char*>(const_cast<char*>(pass.data())),static_cast<int>(pass.size()),nullptr,nullptr);
    fclose(f);
    if(!pwok) { EVP_PKEY_free(key); throw std::runtime_error(opensslError("Не удалось записать закрытый ключ")); }
    f=fopen(pub.string().c_str(),"wb");
    if(!f) { EVP_PKEY_free(key); throw std::runtime_error("Не удалось создать открытый ключ"); }
    int pubok=PEM_write_PUBKEY(f,key); fclose(f); EVP_PKEY_free(key);
    ensure(pubok==1,opensslError("Не удалось записать открытый ключ"));
#ifndef _WIN32
    chmod(priv.string().c_str(), S_IRUSR|S_IWUSR);
    chmod(pub.string().c_str(), S_IRUSR|S_IWUSR|S_IRGRP|S_IROTH);
#endif
}

static Bytes rsaWrap(EVP_PKEY* key, const Bytes& plain, bool encrypt) {
    EVP_PKEY_CTX* ctx=EVP_PKEY_CTX_new(key,nullptr); ensure(ctx,"RSA context error");
    bool ok = encrypt ? EVP_PKEY_encrypt_init(ctx)>0 : EVP_PKEY_decrypt_init(ctx)>0;
    ok = ok && EVP_PKEY_CTX_set_rsa_padding(ctx,RSA_PKCS1_OAEP_PADDING)>0;
    ok = ok && EVP_PKEY_CTX_set_rsa_oaep_md(ctx,EVP_sha256())>0;
    ok = ok && EVP_PKEY_CTX_set_rsa_mgf1_md(ctx,EVP_sha256())>0;
    std::size_t n=0;
    if(ok) ok = (encrypt ? EVP_PKEY_encrypt(ctx,nullptr,&n,plain.data(),plain.size()) : EVP_PKEY_decrypt(ctx,nullptr,&n,plain.data(),plain.size()))>0;
    Bytes out(n);
    if(ok) ok = (encrypt ? EVP_PKEY_encrypt(ctx,out.data(),&n,plain.data(),plain.size()) : EVP_PKEY_decrypt(ctx,out.data(),&n,plain.data(),plain.size()))>0;
    EVP_PKEY_CTX_free(ctx);
    ensure(ok,opensslError(encrypt?"RSA encryption failed":"RSA decryption failed")); out.resize(n); return out;
}

static Bytes aesCrypt(const Bytes& input, const unsigned char* key, const unsigned char* iv, bool encrypt) {
    EVP_CIPHER_CTX* ctx=EVP_CIPHER_CTX_new(); ensure(ctx,"AES context error");
    int ok = encrypt ? EVP_EncryptInit_ex(ctx,EVP_aes_256_cbc(),nullptr,key,iv) : EVP_DecryptInit_ex(ctx,EVP_aes_256_cbc(),nullptr,key,iv);
    ensure(ok==1,opensslError("AES initialization failed"));
    Bytes out(input.size()+EVP_MAX_BLOCK_LENGTH); int n1=0,n2=0;
    ok = encrypt ? EVP_EncryptUpdate(ctx,out.data(),&n1,input.data(),static_cast<int>(input.size()))
                 : EVP_DecryptUpdate(ctx,out.data(),&n1,input.data(),static_cast<int>(input.size()));
    if(ok==1) ok = encrypt ? EVP_EncryptFinal_ex(ctx,out.data()+n1,&n2) : EVP_DecryptFinal_ex(ctx,out.data()+n1,&n2);
    EVP_CIPHER_CTX_free(ctx);
    ensure(ok==1,opensslError("AES operation failed")); out.resize(static_cast<std::size_t>(n1+n2)); return out;
}

static Bytes encryptEnvelope(const Bytes& plain, const fs::path& pubPath) {
    EVP_PKEY* pub=readPublicKey(pubPath);
    std::array<unsigned char,64> master{}; std::array<unsigned char,16> iv{};
    ensure(RAND_bytes(master.data(),static_cast<int>(master.size()))==1 && RAND_bytes(iv.data(),static_cast<int>(iv.size()))==1,
           opensslError("Не удалось получить криптографически стойкие случайные данные"));
    Bytes cipher=aesCrypt(plain,master.data(),iv.data(),true);
    Bytes wrapped=rsaWrap(pub,Bytes(master.begin(),master.end()),true); EVP_PKEY_free(pub);
    Writer w; for(char c:ENC_MAGIC)w.u8(static_cast<unsigned char>(c));
    w.u32(static_cast<std::uint32_t>(wrapped.size())); w.b.insert(w.b.end(),wrapped.begin(),wrapped.end());
    w.b.insert(w.b.end(),iv.begin(),iv.end()); w.u32(static_cast<std::uint32_t>(cipher.size()));
    w.b.insert(w.b.end(),cipher.begin(),cipher.end());
    unsigned int macLen=0; unsigned char mac[EVP_MAX_MD_SIZE]{};
    ensure(HMAC(EVP_sha256(),master.data()+32,32,w.b.data(),w.b.size(),mac,&macLen)!=nullptr && macLen==32,
           opensslError("HMAC generation failed"));
    w.b.insert(w.b.end(),mac,mac+macLen);
    OPENSSL_cleanse(master.data(),master.size());
    return w.b;
}
static Bytes decryptEnvelope(const Bytes& envelope, const fs::path& privPath, const std::string& pass) {
    Reader r(envelope); char magic[8]; for(auto& c:magic)c=static_cast<char>(r.u8());
    ensure(std::equal(std::begin(magic),std::end(magic),std::begin(ENC_MAGIC)),"Неверная сигнатура зашифрованного хранилища");
    // Parse envelope with explicit offset checks.
    std::size_t pos=8;
    auto get32=[&](){ ensure(envelope.size()-pos>=4,"Поврежденный контейнер"); std::uint32_t v=0; for(int i=0;i<4;i++)v|=std::uint32_t(envelope[pos++])<<(i*8); return v; };
    const auto wrappedLen=get32();
    ensure(wrappedLen>0 && wrappedLen<=8192 && envelope.size()-pos>=wrappedLen+16+4+32,"Поврежденный RSA-конверт");
    Bytes wrapped(envelope.begin()+pos,envelope.begin()+pos+wrappedLen); pos+=wrappedLen;
    std::array<unsigned char,16> iv{}; std::copy_n(envelope.begin()+pos,16,iv.begin()); pos+=16;
    const auto cipherLen=get32();
    ensure(cipherLen<=512*1024*1024 && envelope.size()-pos==cipherLen+32,"Некорректная длина шифротекста");
    Bytes cipher(envelope.begin()+pos,envelope.begin()+pos+cipherLen); pos+=cipherLen;
    const std::size_t authenticatedLen=pos;
    const unsigned char* suppliedMac=envelope.data()+pos;
    EVP_PKEY* priv=readPrivateKey(privPath,pass);
    Bytes master=rsaWrap(priv,wrapped,false); EVP_PKEY_free(priv);
    ensure(master.size()==64,"Некорректная длина восстановленного ключа");
    unsigned char mac[EVP_MAX_MD_SIZE]{}; unsigned int macLen=0;
    ensure(HMAC(EVP_sha256(),master.data()+32,32,envelope.data(),authenticatedLen,mac,&macLen)!=nullptr && macLen==32,
           opensslError("HMAC verification failed"));
    ensure(CRYPTO_memcmp(mac,suppliedMac,32)==0,"Проверка целостности не пройдена: файл изменен или ключ неверен");
    Bytes plain=aesCrypt(cipher,master.data(),iv.data(),false);
    OPENSSL_cleanse(master.data(),master.size());
    return plain;
}

class IStorage {
public:
    virtual ~IStorage()=default;
    virtual void save(const Journal& db)=0;
    virtual Journal load()=0;
};
class EncryptedBinaryStorage final : public IStorage {
    fs::path dbPath_, pubPath_, privPath_;
    std::string pass_;
public:
    EncryptedBinaryStorage(fs::path db, fs::path pub, fs::path priv, std::string pass)
        : dbPath_(std::move(db)),pubPath_(std::move(pub)),privPath_(std::move(priv)),pass_(std::move(pass)) {}
    ~EncryptedBinaryStorage() override {
        if (!pass_.empty()) OPENSSL_cleanse(pass_.data(), pass_.size());
    }
    void save(const Journal& db) override {
        Bytes plain=serialize(db); Bytes encrypted=encryptEnvelope(plain,pubPath_); writeFileAtomic(dbPath_,encrypted);
        OPENSSL_cleanse(plain.data(),plain.size());
    }
    Journal load() override {
        if(!fs::exists(dbPath_)) return Journal{};
        Bytes encrypted=readFile(dbPath_); Bytes plain=decryptEnvelope(encrypted,privPath_,pass_);
        try {
            Journal db=deserialize(plain);
            OPENSSL_cleanse(plain.data(),plain.size());
            return db;
        } catch(...) {
            OPENSSL_cleanse(plain.data(),plain.size());
            throw;
        }
    }
};

static std::string gradeLabel(const Result& r) {
    if(r.type()==AssessmentType::Test) return r.grade()?"зачтено":"не зачтено";
    switch(r.grade()) {case 2:return "неудовлетворительно";case 3:return "удовлетворительно";case 4:return "хорошо";case 5:return "отлично";default:return "ошибка";}
}
static std::string ask(const std::string& prompt) { std::cout<<prompt; std::string s; if(!std::getline(std::cin,s)) throw std::runtime_error("Ввод завершен пользователем или потоком данных"); return s; }

// Read a passphrase without echoing characters when attached to an interactive terminal.
// When stdin is redirected (automated tests), use getline so scripted tests remain reproducible.
static std::string askSecret(const std::string& prompt) {
    std::cout << prompt << std::flush;
    std::string value;
#ifdef _WIN32
    if (_isatty(_fileno(stdin))) {
        while (true) {
            int ch = _getch();
            if (ch == '\r' || ch == '\n') break;
            if (ch == 8) { if (!value.empty()) value.pop_back(); continue; }
            if (ch == 0 || ch == 0xE0) { (void)_getch(); continue; }
            if (ch >= 32 && ch <= 126) value.push_back(static_cast<char>(ch));
        }
        std::cout << '\n';
        return value;
    }
#else
    termios oldState{};
    if (isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &oldState) == 0) {
        termios hiddenState = oldState;
        hiddenState.c_lflag &= static_cast<tcflag_t>(~ECHO);
        if (tcsetattr(STDIN_FILENO, TCSANOW, &hiddenState) == 0) {
            std::getline(std::cin, value);
            (void)tcsetattr(STDIN_FILENO, TCSANOW, &oldState);
            std::cout << '\n';
            return value;
        }
    }
#endif
    std::getline(std::cin, value);
    return value;
}

static int askInt(const std::string& prompt,int lo,int hi) {
    while(true) { std::string s=ask(prompt); try { std::size_t n=0; int v=std::stoi(s,&n); if(n==s.size()&&v>=lo&&v<=hi)return v; } catch(...){} std::cout<<"Некорректное значение. Допустимо от "<<lo<<" до "<<hi<<".\n"; }
}
static void printAll(const Journal& db) {
    if(db.results().empty()) { std::cout<<"Результатов пока нет.\n"; return; }
    for(const auto& r:db.results()) {
        const auto* s=db.student(r.studentBook());
        std::cout<<r<<" | "<<(s?s->fullName():"?")<<" | группа "<<(s?s->group():"?")<<" | преподаватель "<<r.teacherName()<<"\n";
    }
}
static void addStudentUI(Journal& db) {
    std::string name=ask("Фамилия и инициалы: "); int year=askInt("Год поступления: ",2000,2100);
    std::string group=ask("Группа: "), book=ask("Номер зачетной книжки: "), inst=ask("Институт (сокращенно): "), dep=ask("Кафедра (сокращенно): ");
    ensure(db.addStudent(Student(name,year,group,book,inst,dep)),"Не удалось добавить студента: проверьте обязательные поля и уникальность номера книжки");
    std::cout<<"Студент добавлен.\n";
}
static void addEnrollmentUI(Journal& db) {
    std::string book=ask("Номер зачетной книжки: "), disc=ask("Дисциплина: "); int sem=askInt("Семестр: ",1,12);
    ensure(db.addEnrollment({book,disc,sem}),"Не удалось добавить назначение: студент отсутствует или назначение уже существует");
    std::cout<<"Дисциплина назначена студенту.\n";
}
static void addResultUI(Journal& db) {
    std::string book=ask("Номер зачетной книжки: "); ensure(db.student(book)!=nullptr,"Студент с таким номером не найден");
    std::string disc=ask("Наименование дисциплины: "), teacher=ask("Преподаватель (Фамилия И.О.): ");
    std::string position=ask("Должность преподавателя: "), unit=ask("Подразделение преподавателя: ");
    int sem=askInt("Номер семестра: ",1,12); int type=askInt("Вид аттестации (1 — экзамен, 2 — зачет): ",1,2);
    std::string date=ask("Дата (ГГГГ-ММ-ДД): "); int grade=askInt(type==1?"Оценка (2–5): ":"Результат (0 — не зачтено, 1 — зачтено): ",type==1?2:0,type==1?5:1);
    ensure(Date(date).valid(),"Некорректный формат даты");
    ensure(db.addResult(Result(0,book,teacher,position,unit,disc,sem,type==1?AssessmentType::Exam:AssessmentType::Test,Date(date),grade)),"Не удалось добавить результат");
    std::cout<<"Результат добавлен.\n";
}
static void editResultUI(Journal& db) {
    printAll(db); auto id=static_cast<std::uint32_t>(askInt("ID результата: ",1,INT_MAX));
    auto it=std::find_if(db.results().begin(),db.results().end(),[&](const Result& r){return r.id()==id;});
    ensure(it!=db.results().end(),"Запись не найдена");
    int g=askInt(it->type()==AssessmentType::Exam?"Новая оценка (2–5): ":"Новый результат (0/1): ",it->type()==AssessmentType::Exam?2:0,it->type()==AssessmentType::Exam?5:1);
    ensure(db.editGrade(id,g),"Не удалось изменить запись"); std::cout<<"Оценка изменена.\n";
}
static void removeResultUI(Journal& db) {
    printAll(db); auto id=static_cast<std::uint32_t>(askInt("ID результата для удаления: ",1,INT_MAX));
    if(ask("Подтвердить удаление? (да/нет): ")!="да") { std::cout<<"Удаление отменено.\n"; return; }
    ensure(db.removeResult(id),"Запись не найдена"); std::cout<<"Запись удалена.\n";
}
static void debtUI(const Journal& db) {
    auto disc=ask("Дисциплина: "); auto rows=db.debts(disc);
    std::cout<<"Академическая задолженность по дисциплине «"<<disc<<"»:\n";
    if(rows.empty()) std::cout<<"Задолженность не выявлена.\n";
    for(const auto& x:rows) std::cout<<x.student->fullName()<<" | "<<x.student->group()<<" | книжка "<<x.student->recordBook()<<" | семестр "<<x.semester<<" | "<<x.status<<"\n";
}
static void goodUI(const Journal& db) {
    auto groups=db.goodStudents();
    if(groups.empty()) { std::cout<<"Недостаточно данных: для выборки нужны результаты как минимум двух сессий.\n"; return; }
    for(const auto& [group,students]:groups) { std::cout<<"Группа "<<group<<":\n"; for(auto* s:students) std::cout<<"  "<<s->fullName()<<" | "<<s->recordBook()<<"\n"; }
}
static void statementUI(const Journal& db) {
    auto disc=ask("Дисциплина: "); auto rows=db.statement(disc);
    std::cout<<"Ведомость по дисциплине «"<<disc<<"»\n";
    if(rows.empty()) std::cout<<"Записи не найдены.\n";
    for(const auto* r:rows) { auto* s=db.student(r->studentBook()); std::cout<<r->date().str()<<" | семестр "<<r->semester()<<" | "<<(r->type()==AssessmentType::Exam?"экзамен":"зачет")<<" | "<<(s?s->group():"?")<<" | "<<(s?s->fullName():"?")<<" | "<<r->teacherName()<<" | "<<gradeLabel(*r)<<"\n"; }
}
static void interactive(const fs::path& dbPath,const fs::path& keysDir) {
    fs::path pub=keysDir/"rsa_public.pem", priv=keysDir/"rsa_private.pem";
    if(!fs::exists(pub)||!fs::exists(priv)) {
        std::cout<<"Пара RSA-ключей не найдена. Создание RSA-4096.\n";
        auto p1=askSecret("Придумайте пароль закрытого ключа (не менее 10 символов): ");
        auto p2=askSecret("Повторите пароль: "); ensure(p1==p2,"Пароли не совпадают"); generateKeys(keysDir,p1);
    }
    std::string pass=askSecret("Пароль закрытого RSA-ключа: ");
    EncryptedBinaryStorage storage(dbPath,pub,priv,std::move(pass)); Journal db=storage.load();
    while(true) {
        std::cout<<"\n=== ЖУРНАЛ ПРОМЕЖУТОЧНОЙ АТТЕСТАЦИИ ===\n"
                 <<"1. Показать результаты\n2. Добавить студента\n3. Назначить дисциплину студенту\n4. Добавить результат аттестации\n"
                 <<"5. Изменить оценку\n6. Удалить результат\n7. Выборка: академическая задолженность\n8. Выборка: хорошо и отлично за две последние сессии\n"
                 <<"9. Ведомость по дисциплине\n0. Сохранить и выйти\n";
        std::string choice=ask("Выберите пункт: ");
        try {
            if(choice=="1") printAll(db);
            else if(choice=="2") addStudentUI(db);
            else if(choice=="3") addEnrollmentUI(db);
            else if(choice=="4") addResultUI(db);
            else if(choice=="5") editResultUI(db);
            else if(choice=="6") removeResultUI(db);
            else if(choice=="7") debtUI(db);
            else if(choice=="8") goodUI(db);
            else if(choice=="9") statementUI(db);
            else if(choice=="0") { storage.save(db); std::cout<<"База сохранена в зашифрованном виде: "<<dbPath<<"\n"; break; }
            else std::cout<<"Неизвестный пункт меню.\n";
        } catch(const std::exception& e) { std::cout<<"Операция не выполнена: "<<e.what()<<"\n"; }
    }
}

static Journal demoDatabase() {
    Journal db;
    db.addStudent(Student("Иванов И.И.",2024,"БББО-14-25","TEST-001","ИКиЦТ","КБ-2"));
    db.addStudent(Student("Смирнова А.А.",2024,"БББО-14-25","TEST-002","ИКиЦТ","КБ-2"));
    db.addStudent(Student("Кузнецов Д.Д.",2024,"БББО-15-25","TEST-003","ИКиЦТ","КБ-2"));
    db.addEnrollment({"TEST-001","Алгоритмы",3}); db.addEnrollment({"TEST-001","Алгоритмы",4});
    db.addEnrollment({"TEST-002","Алгоритмы",3}); db.addEnrollment({"TEST-002","Алгоритмы",4});
    db.addEnrollment({"TEST-003","Алгоритмы",3}); db.addEnrollment({"TEST-003","Алгоритмы",4});
    db.addResult(Result(0,"TEST-001","Петров П.П.","доцент","КБ-2","Алгоритмы",3,AssessmentType::Exam,Date("2026-01-20"),4));
    db.addResult(Result(0,"TEST-001","Петров П.П.","доцент","КБ-2","Алгоритмы",4,AssessmentType::Exam,Date("2026-06-20"),5));
    db.addResult(Result(0,"TEST-002","Петров П.П.","доцент","КБ-2","Алгоритмы",3,AssessmentType::Exam,Date("2026-01-20"),3));
    db.addResult(Result(0,"TEST-002","Петров П.П.","доцент","КБ-2","Алгоритмы",4,AssessmentType::Exam,Date("2026-06-20"),2));
    db.addResult(Result(0,"TEST-003","Петров П.П.","доцент","КБ-2","Алгоритмы",3,AssessmentType::Exam,Date("2026-01-20"),5));
    db.addResult(Result(0,"TEST-003","Петров П.П.","доцент","КБ-2","Алгоритмы",4,AssessmentType::Exam,Date("2026-06-20"),4));
    db.addEnrollment({"TEST-002","Базы данных",4}); // no result = debt, demonstrates absent grade
    return db;
}

static int selfTest(const fs::path& root) {
    fs::remove_all(root); fs::create_directories(root);
    const std::string pass="SelfTest-Only-2026!";
    const fs::path keys=root/"keys"; generateKeys(keys,pass);
    const fs::path dbfile=root/"data"/"attestation.enc";
    EncryptedBinaryStorage storage(dbfile,keys/"rsa_public.pem",keys/"rsa_private.pem",pass);
    Journal db=demoDatabase();
    // 1. Three mandatory queries
    auto debts=db.debts("Алгоритмы"); ensure(debts.size()==1 && debts[0].student->recordBook()=="TEST-002","Выборка задолженности по неудовлетворительной оценке не прошла");
    auto missing=db.debts("Базы данных"); ensure(missing.size()==1 && missing[0].status=="нет результата","Выборка задолженности по отсутствующему результату не прошла");
    auto top=db.goodStudents(); ensure(top.size()==2 && top["БББО-14-25"].size()==1 && top["БББО-15-25"].size()==1,"Выборка отличников/хорошистов не прошла");
    Journal missingResultCase=demoDatabase();
    ensure(missingResultCase.addEnrollment({"TEST-001","Базы данных",4}),"Не удалось добавить тестовое назначение без результата");
    auto strictTop=missingResultCase.goodStudents();
    ensure(strictTop["БББО-14-25"].empty(),"Студент с отсутствующим результатом ошибочно признан успевающим");
    auto statement=db.statement("Алгоритмы"); ensure(statement.size()==6,"Ведомость сформирована неверно");
    // 2. CRUD
    ensure(db.editGrade(1,3),"Изменение результата не сработало"); ensure(db.removeResult(1),"Удаление результата не сработало");
    ensure(db.addResult(Result(0,"TEST-001","Петров П.П.","доцент","КБ-2","Алгоритмы",3,AssessmentType::Exam,Date("2026-01-20"),4)),"Добавление результата не сработало");
    // 3. Encrypted persistence round trip
    Bytes expected=serialize(db); storage.save(db); ensure(fs::exists(dbfile),"Зашифрованный файл не создан");
    Journal restored=storage.load(); Bytes actual=serialize(restored); ensure(expected==actual,"Данные не совпали после сохранения и загрузки");
    // 4. Tamper detection
    Bytes encrypted=readFile(dbfile); encrypted.back()^=0x01; writeFileAtomic(root/"tampered.enc",encrypted);
    bool rejected=false;
    try { EncryptedBinaryStorage bad(root/"tampered.enc",keys/"rsa_public.pem",keys/"rsa_private.pem",pass); (void)bad.load(); }
    catch(const std::exception&) { rejected=true; }
    ensure(rejected,"Поврежденный файл не был отклонен");
    bool wrongPassRejected=false;
    try { EncryptedBinaryStorage bad(dbfile,keys/"rsa_public.pem",keys/"rsa_private.pem","Definitely-Wrong-Passphrase"); (void)bad.load(); }
    catch(const std::exception&) { wrongPassRejected=true; }
    ensure(wrongPassRejected,"Неверный пароль ключа не был отклонен");
    ensure(!Date("2026-02-31").valid() && !Result::validGrade(AssessmentType::Exam,1),"Проверка формата даты/оценки не работает");
    std::cout<<"[PASS] Выборка №1: оценка 2 и отсутствие результата по назначенной дисциплине\n";
    std::cout<<"[PASS] Выборка №2: группировка по группам за две последние сессии\n";
    std::cout<<"[PASS] Отсутствующий результат блокирует статус успевающего\n";
    std::cout<<"[PASS] Выборка №3: ведомость по выбранной дисциплине\n";
    std::cout<<"[PASS] CRUD: добавление, изменение, удаление\n";
    std::cout<<"[PASS] Бинарная сериализация и восстановление без потери данных\n";
    std::cout<<"[PASS] OpenSSL AES-256-CBC + RSA-4096 OAEP-SHA256 + HMAC-SHA256\n";
    std::cout<<"[PASS] Контроль целостности: изменение шифротекста обнаружено\n";
    std::cout<<"[PASS] Неверный пароль закрытого ключа отклонен\n";
    std::cout<<"[PASS] Валидация некорректной даты и оценки\n";
    std::cout<<"ИТОГ: 10/10 проверок пройдены. Тестовые файлы: "<<root<<"\n";
    return 0;
}

int main(int argc,char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    try {
        fs::path root=fs::current_path();
        fs::path db=root/"data"/"attestation.enc";
        fs::path keys=root/"keys";
        std::string mode="interactive";
        for(int i=1;i<argc;i++) {
            std::string a=argv[i];
            if(a=="--self-test") mode="self-test";
            else if(a=="--demo") mode="demo";
            else if(a=="--db" && i+1<argc) db=argv[++i];
            else if(a=="--keys" && i+1<argc) keys=argv[++i];
            else if(a=="--help") {
                std::cout<<"Использование: attestation_app [--self-test | --demo] [--db PATH] [--keys DIR]\n";
                return 0;
            } else throw std::runtime_error("Неизвестный аргумент: "+a);
        }
        if(mode=="self-test") return selfTest(root/"test_output");
        if(mode=="demo") {
            if (db == root/"data"/"attestation.enc") db = root/"demo"/"attestation.enc";
            if (keys == root/"keys") keys = root/"demo"/"keys";
            fs::create_directories(keys); const std::string pass="Demo-Only-Change-Me-2026!";
            if(!fs::exists(keys/"rsa_private.pem")||!fs::exists(keys/"rsa_public.pem")) generateKeys(keys,pass);
            EncryptedBinaryStorage storage(db,keys/"rsa_public.pem",keys/"rsa_private.pem",pass);
            Journal demo=demoDatabase(); storage.save(demo);
            Journal loaded=storage.load();
            std::cout<<"Демонстрационная база зашифрована и повторно загружена. Записей: "<<loaded.results().size()<<"\n";
            std::cout<<"\nВЫБОРКА №1 — задолженность по дисциплине «Алгоритмы»:\n";
            for(const auto& x:loaded.debts("Алгоритмы")) std::cout<<x.student->fullName()<<" | "<<x.student->group()<<" | семестр "<<x.semester<<" | "<<x.status<<"\n";
            std::cout<<"\nВЫБОРКА №2 — успеваемость на «хорошо» и «отлично» за две последние сессии:\n";
            for(const auto& [group,students]:loaded.goodStudents()) { std::cout<<"Группа "<<group<<":\n"; for(auto* s:students) std::cout<<"  "<<s->fullName()<<" | "<<s->recordBook()<<"\n"; }
            std::cout<<"\nВЫБОРКА №3 — ведомость по дисциплине «Алгоритмы»:\n";
            for(const auto* r:loaded.statement("Алгоритмы")) { const auto* s=loaded.student(r->studentBook()); std::cout<<r->date().str()<<" | семестр "<<r->semester()<<" | "<<(s?s->group():"?")<<" | "<<(s?s->fullName():"?")<<" | "<<gradeLabel(*r)<<"\n"; }
            std::cout<<"\nДемонстрационный пароль закрытого ключа: "<<pass<<" (только для изолированного учебного каталога).\n";
            return 0;
        }
        interactive(db,keys);
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<"КРИТИЧЕСКАЯ ОШИБКА: "<<e.what()<<"\n";
        ERR_print_errors_fp(stderr);
        return 1;
    }
}
